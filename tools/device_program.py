"""What a program for one device shows, and its files: the part of create_project.py that knows a device.

A device describes itself in descriptor.bin; telemetry_codegen of the Telemetry SDK reads it. Here each Field
that a person chose gets what fits it (look(), one table of rules), and the files of the template
examples/qt_device become a program around these Fields (files()). Nothing is written here.

Units and ranges do not go into the program: it asks the device each time. The names of a list do.
May still change. MIT.
"""
from decimal import Decimal
from fractions import Fraction
import json
import math
from pathlib import Path
import re
import sys


# A place of its own in the window, and a curve on the plot.
MOST_PLACES, MOST_CURVES = 12, 16
# What a Field becomes, by names that stay.
BECOMES = ('number', 'slider', 'entry', 'check', 'list', 'word', 'line', 'curve', 'nothing')
CONTROLS = ('slider', 'entry', 'check', 'list')
BOOL, F32, F64 = 1, 10, 11
SCALAR, ENUM, STRUCT, ARRAY = 1, 2, 3, 4
# A number of QML's holds every whole number to here.
EXACT = 2 ** 53 - 1

# An id is looked for before a property of the element it is written in: `text` inside a Label would be
# the Field and not the Label's text. So no Field gets a word for its id that the elements of the window
# have, or QML, or JavaScript. tests/qt_device/made.py holds the list to the installed Qt.
WORDS = frozenset('''
accepted action activated active add advance alert anchors antialiasing available background baseline bottom busy
canceled checkable checked children clear click clicked clip close closing color columns contains copy count cut data
decrease delegate deselect destroy displaced display down dragging editable elide enabled execute find finished flags
flat flick flicking flow focus font footer from handle header height hide high highlight highlighted horizontal hovered
icon increase indicator insert interactive interval layer left length live locale low lower mirrored modality model move
moved moving opacity orientation outcome padding palette parent paste path policy populate popup position pressed problem
raise rebound redo released remove resources right rotation rows scale screen section select session show size smooth
spacing state states status style text title to toggle toggled top transform transitions tristate truncated undo unit
update validator value vertical visibility visible wanted width writable write writing x y z
activeFocus availableHeight availableWidth contentHeight contentItem contentWidth currentIndex currentItem currentText
currentValue displayText editText implicitHeight implicitWidth maximumHeight maximumLength maximumWidth minimumHeight
minimumWidth objectName outOfRange outcomeText readOnly selectedText snapMode stepSize textFormat visualPosition wrapMode
writeOutcome writeOutcomeText
index modelData alias component double id import int list on pragma property real required signal string url var
arguments console eval globalThis undefined
last shown held digits codes typed content window reading one line calculation rules main name field device
now answer say said more connection signals slots emit foreach forever
'''.split())


class NotOne(ValueError):
    """A file that is no device's description. why: not-one, newer, older or damaged."""

    def __init__(self, words, why):
        super().__init__(words)
        self.why = why


class Device:
    """A description, and what is needed of telemetry_codegen to read it."""

    def __init__(self, data, codegen):
        """codegen: the folder telemetry_codegen of the SDK."""
        if str(Path(codegen).parent) not in sys.path:
            sys.path.insert(0, str(Path(codegen).parent))
        from telemetry_codegen import answers, load_schema, naming, parser, values
        self.data, self.values, self.split, self.keywords = data, values, parser.split_path, naming.KEYWORDS
        try:
            self.schema = load_schema(data)
        except parser.InvalidDescriptor as error:
            problem = answers.description_problem(data, error, True)
            why = {'descriptor-newer': 'newer', 'descriptor-older': 'older', 'not-a-descriptor': 'not-one'}
            raise NotOne(problem.words(), why.get(problem.state, 'damaged')) from None
        self.found = {}
        for endpoint in self.schema.endpoints:
            path = self.schema.endpoint_path(endpoint)
            if path not in self.found or self.found[path].category != 1:
                self.found[path] = endpoint

    @staticmethod
    def plain(text):
        """A name in the letters a-z, digits and _; '' when nothing of it can be written so."""
        from telemetry_codegen.device_names import NO_NAME, safe_name
        plain = safe_name(text)
        return '' if plain == NO_NAME else plain

    @staticmethod
    def name_beside(file):
        """What the device calls itself, where its identity.bin was saved beside its description."""
        from telemetry_codegen.identity import parse_identity
        try:
            identity = parse_identity(file.with_name('identity.bin').read_bytes())
        except OSError:
            return ''
        return identity.name if identity else ''

    @property
    def counted(self):
        """How many Commands and Services it has."""
        return {word: sum(endpoint.category == category for endpoint in self.schema.endpoints)
                for word, category in (('commands', 2), ('services', 3))}

    @property
    def fields(self):
        return [self.schema.endpoint_path(endpoint) for endpoint in self.schema.endpoints if endpoint.category == 1]

    def in_cpp(self):
        """The names that typed C++ writes otherwise than the device: signals is a word of Qt."""
        from telemetry_codegen.generators.session import accesses
        other = {}
        for endpoint, chain in zip(self.schema.endpoints, accesses(self.schema)):
            split = self.split(self.schema.endpoint_path(endpoint))
            for name, symbol in zip(split[0] if split else (), chain.split('.')):
                if name != symbol:
                    other[name] = symbol
        return other

    def rows(self, path):
        """The values at a path: one, or each of a struct's."""
        split = self.split(path)
        inside = split[1] if split else ''
        endpoint = self.found.get(path[:len(path) - len(inside)])
        if endpoint is None:
            return [Row(path, why='absent')]
        if endpoint.category != 1:
            return [Row(path, why='command' if endpoint.category == 2 else 'service')]
        kind, limits = endpoint.value_type, self.schema.field_limits(endpoint)
        types = self.schema.types
        at = 0
        for part in re.finditer(r'\.((?:\\.|[^.\[\]\\])+)|\[(\d+)\]', inside):
            item = types[kind]
            if part.start() != at:
                break
            at = part.end()
            if part[1] and item['kind'] == STRUCT:
                name = re.sub(r'\\(.)', r'\1', part[1])
                index = next((index for index, (_, member) in enumerate(item['members']) if member == name), None)
                if index is None:
                    return [Row(path, why='absent')]
                limits = self.schema.member_limits(kind).get(index, {})
                kind = item['members'][index][0]
            elif part[2] and item['kind'] == ARRAY and int(part[2]) < item['count']:
                kind = item['element']  # what an array declares is of each of its numbers
            else:
                return [Row(path, why='absent')]
        if at != len(inside):
            return [Row(path, why='absent')]
        return list(self._inside(path, kind, limits, endpoint.capabilities == 3, not inside))

    def _inside(self, path, kind, limits, writable, whole):
        item = self.schema.types[kind]
        if item['kind'] == STRUCT:
            members = self.schema.member_limits(kind)
            for index, (child, name) in enumerate(item['members']):
                name = re.sub(r'([\\/.\[\]])', r'\\\1', name)
                yield from self._inside(f'{path}.{name}', child, members.get(index, {}), writable, False)
        elif item['kind'] == ARRAY:
            count, inner = 1, item
            while inner['kind'] == ARRAY:
                count, inner = count * inner['count'], self.schema.types[inner['element']]
            yield Row(path, why='array', count=count)
        elif item['kind'] == ENUM:
            yield Row(path, code=self.schema.types[item['underlying']]['code'], names=item['entries'], writable=writable, whole=whole)
        else:
            text = {name: self.values.number_text(value, item['code']) for name, value in (
                ('low', limits.get('range', (None, None))[0]), ('high', limits.get('range', (None, None))[1]),
                ('step', limits.get('step'))) if value is not None}
            yield Row(path, code=item['code'], unit=limits.get('unit', ''), writable=writable, whole=whole, **text)


class Row:
    """One value of the device in the window. low, high and step are texts, as the device's own numbers read."""

    def __init__(self, path, *, why='', count=0, code=0, unit='', low=None, high=None, step=None, names=(), writable=False,
                 whole=False):
        self.path, self.why, self.count, self.code, self.unit = path, why, count, code, unit
        self.low, self.high, self.names, self.writable, self.whole = low, high, names, writable, whole
        self.becomes, self.plot, self.id, self.name = 'nothing', False, '', ''
        self.real = code in (F32, F64)
        # So many digits after the point as the device's step calls for, or a two hundredth of its range; None:
        # it does not say how fine the number is.
        self.digits = None if self.real else 0
        span = float(high) - float(low) if low is not None else 0
        if step is not None:
            self.digits = max(0, -Decimal(step).normalize().as_tuple().exponent)
        elif self.real and span > 0 and math.isfinite(span):
            self.digits = min(9, max(0, math.ceil(-math.log10(span / 200))))
        self.step = step if step is not None or self.digits is None else format(Decimal(1).scaleb(-self.digits), 'f')

    @property
    def number(self):
        return bool(self.code) and self.code != BOOL and not self.names

    def choose(self, writing):
        """The table of the rules: what this value gets in the window."""
        if self.why:
            self.becomes = 'nothing'
        elif not (writing and self.writable):
            self.becomes = 'number' if self.number else 'word'
        elif self.names:
            self.becomes = 'list'
        elif self.code == BOOL:
            self.becomes = 'check'
        else:
            slides = (self.low is not None and self.step is not None
                      and max(abs(Decimal(self.low)), abs(Decimal(self.high))) <= EXACT
                      and Decimal(self.high) - Decimal(self.low) >= Decimal(self.step))
            self.becomes = 'slider' if slides else 'entry'

    def facts(self):
        """For whoever asked: numbers as numbers, and only what there is to say."""
        def number(text):
            value = Fraction(text)
            return int(value) if value.denominator == 1 else float(text)
        facts = {'path': self.path, 'becomes': self.becomes}
        if self.why:
            facts['why'] = self.why
        if self.count:
            facts['count'] = self.count
        if self.unit:
            facts['unit'] = self.unit
        if self.low is not None:
            facts.update(low=number(self.low), high=number(self.high))
        if self.becomes == 'slider':
            facts['step'] = number(self.step)
        if self.names:
            facts['names'] = [name for _, name in self.names]
        if not self.why:
            facts['plot'] = self.plot
        return facts


class Look:
    """The window's Fields: those with a place, those in the list beside the plot, the curves."""

    def __init__(self, device, fields=(), lines=(), curves=None, writing=False):
        """curves: None for the ones that go together by themselves, the numbers in the unit of the first."""
        self.device, self.writing = device, writing
        self.rows, taken = [], {}

        def take(paths, line):
            for path in paths:
                for row in device.rows(path):
                    if row.path in taken:
                        continue
                    row.choose(writing)
                    if line and not row.why:
                        row.becomes = 'line'
                    taken[row.path] = row
                    self.rows.append(row)
        take(fields, False)
        take(lines, True)
        if curves is None:
            first = next((row for row in self.placed if row.number), None)
            alike = [row for row in self.rows if first and not row.why and row.number and row.unit == first.unit]
            self.curves = (alike if first and first.unit else [first] if first else [])[:MOST_CURVES]
        else:
            self.curves = []
            for path in curves:
                for row in device.rows(path):
                    if row.path not in taken:
                        taken[row.path] = row
                        self.rows.append(row)
                        row.becomes = 'nothing' if row.why else 'curve'
                    row = taken[row.path]
                    if not row.why and row not in self.curves:
                        self.curves.append(row)
        for row in self.curves:
            row.plot = True
        self.name(self.placed)

    @property
    def placed(self):
        return [row for row in self.rows if row.becomes not in ('line', 'curve', 'nothing')]

    @property
    def listed(self):
        return [row for row in self.rows if row.becomes == 'line']

    @property
    def absent(self):
        """What the device does not have, or calls and does not read."""
        return [row.path for row in self.rows if row.why in ('absent', 'command', 'service')]

    def _parts(self, path):
        """motor/Config.gain[2] as ['motor', '/Config', '.gain[2]'], each as the device writes it, and how many
        of them are inside the Field."""
        segments, inside = self.device.split(path)
        parts = [segments[0], *('/' + segment for segment in segments[1:])]
        for part in re.finditer(r'\.((?:\\.|[^.\[\]\\])+)|(\[\d+\])', inside):
            if part[1]:
                parts.append('.' + re.sub(r'\\(.)', r'\1', part[1]))
            else:
                parts[-1] += part[2]
        return parts, len(parts) - len(segments)

    def _id(self, parts):
        words = []
        for part in parts:
            word = part if part.isascii() else self.device.plain(part)
            words += re.findall('[A-Za-z0-9]+', word)
        if not words:
            return 'field'
        # Speed is speed, PIDGain is pidGain, DC is dc.
        first = re.sub(r'^[A-Z]+(?=[A-Z][a-z]|[^A-Za-z]|$)|^[A-Z]', lambda found: found[0].lower(), words[0])
        name = first + ''.join(word[0].upper() + word[1:] for word in words[1:])
        return 'n' + name if name[0].isdigit() else name

    def name(self, rows):
        """The last part of the path, or its place in the struct; two that end alike take what stands in front."""
        parts, count = {}, {}
        for row in rows:
            parts[row.path], inside = self._parts(row.path)
            count[row.path] = max(1, inside)
        while True:
            alike = {}
            for row in rows:
                alike.setdefault(self._id(parts[row.path][-count[row.path]:]).casefold(), []).append(row.path)
            longer = [path for paths in alike.values() if len(paths) > 1 for path in paths if count[path] < len(parts[path])]
            if not longer:
                break
            for path in longer:
                count[path] += 1
        used = set()
        for row in rows:
            own = parts[row.path][-count[row.path]:]
            name = base = self._id(own)
            if name in WORDS or name in self.device.keywords:
                name = base = name + 'Field'
            number = 2
            # The slider of target is targetSlider.
            while used & {name, name + 'Slider', name + 'Entry'}:
                name, number = f'{base}{number}', number + 1
            used |= {name} | ({name + 'Slider'} if row.becomes == 'slider' else {name + 'Entry'} if row.becomes == 'entry' else set())
            row.id, row.name = name, ''.join(own).lstrip('/.')


def quoted(text):
    """A text for QML and JavaScript."""
    return json.dumps(text, ensure_ascii=False).replace('\u2028', '\\u2028').replace('\u2029', '\\u2029')


def replaced(text, *changes, where):
    """The template with something else in it; each is (what, by what, how often it stands there). All in one go: what is
    put in, a path or a name of the device's, is not looked through again."""
    for old, _, times in changes:
        if text.count(old) != times:
            raise ValueError(f'The template changed at {old!r} in {where}; update the creator')
    new = {old: by for old, by, _ in changes}
    return re.sub('|'.join(map(re.escape, new)), lambda found: new[found[0]], text) if new else text


def block(text, begins):
    """An element of the template with everything in it, its first line without the indent."""
    start = text.index(begins)
    depth = 0
    for place in range(start, len(text)):
        depth += {'{': 1, '}': -1}.get(text[place], 0)
        if depth == 0 and text[place] == '}':
            break
    indent = text.rindex('\n', 0, start) + 1
    return text[start:place + 1].replace('\n' + text[indent:start], '\n')


def indented(text, depth):
    pad = '    ' * depth
    return ''.join(pad + line + '\n' if line else '\n' for line in text.rstrip('\n').split('\n'))


class Examples:
    """A class in C++ and a script about Fields of this device, made of the template's Heating and in its manner."""
    files = ('Calculation.cpp', 'Calculation.hpp', 'Rules.js')

    def __init__(self, look):
        self.look = look
        everything = [row for path in look.device.fields for row in look.device.rows(path) if row.number]
        for row in everything:
            row.choose(look.writing)
        known = {row.path: row for row in look.rows}
        numbers = [row for row in look.rows if row.number]
        everything = numbers + [row for row in everything if row.path not in known]
        # Written from C++ only whole: a member of a struct is not.
        changed = [row for row in everything if row.writable and row.whole and look.writing]
        self.changes = next((row for kind in ('slider', '') for row in changed if kind in ('', row.becomes)), None)
        self.row = self.changes or next(iter(everything), None)
        # The script compares two in one unit, or one with nothing.
        first = next((row for row in numbers if row is not self.row), None) or self.row
        alike = [row for row in numbers if first and row is not first and row.unit == first.unit]
        self.compared = sorted([first, *alike[:1]], key=everything.index) if first else []
        look.name(list(dict.fromkeys([*look.placed, *filter(None, [self.row, *self.compared])])))

    def __bool__(self):
        return self.row is not None

    @property
    def step(self):
        return self.row.step or '1'

    @property
    def button(self):
        return self.row.name + ' + ' + self.step if self.changes else 'Read ' + self.row.name

    def cpp(self, template):
        """Calculation.cpp of the template's Heating.cpp: the same steps, about another Field."""
        row = self.row
        kind = {F32: 'float', F64: 'double', 6: 'qint64', 8: 'quint64', 9: 'qint64'}.get(row.code, 'int')
        path = c_string(row.path)
        if self.changes:
            step = self.step + 'F' if row.code == F32 and not float(self.step).is_integer() else self.step
            # The template's own names first: the device may have the same ones in its paths.
            text = re.sub(r'\blimit\b', row.id, self._called(template).replace('warmer', 'more'))
            return replaced(text, ('"room/Limit"', path, 1), ('<float>', '<' + kind + '>', 1), ('0.5F', step, 1),
                            ('"Half a degree more"', c_string(f'{row.name}: {self.step} more'), 1), where='Heating.cpp')
        written = 'now.value()' if kind == 'QString' else 'QString::number(now.value())'
        return ('#include "Calculation.hpp"\n\nvoid Calculation::read()\n{\n\tsay({}); // what was said of the time before\n'
                f'\tsession->connection()->endpoint({path}).read<{kind}>(this, [this](const auto& now) {{\n'
                f'\t\tsay(now ? {c_string(row.name + " was ")} + {written} : now.problem());\n\t}});\n}}\n')

    @staticmethod
    def _called(text):
        return text.replace('Heating', 'Calculation')

    def hpp(self, template):
        said, called = 'Half a degree more: read, change, write.', 'void warmer();'
        return replaced(self._called(template), (said, (f'{self.step}{" " + self.row.unit if self.row.unit else ""} more: read, change, write.'
                                          if self.changes else 'Asks the device once, and says what it answered.'), 1),
                        (called, 'void more();' if self.changes else 'void read();', 1), where='Heating.hpp')

    def script(self):
        rows = self.compared
        ids = [row.id for row in rows]
        missing = ' || '.join(name + ' === undefined' for name in ids)
        other, named = (ids[1], rows[1].name) if len(ids) == 2 else ('0', 'zero')
        return ('// Logic of your own, in plain JavaScript.\n'
                f'function compared({", ".join(ids)}) {{\n    return {missing} ? "" : {ids[0]} < {other} ? '
                f'{quoted(rows[0].name + " is below " + named)} : {quoted(rows[0].name + " is not below " + named)}\n}}\n')


def c_string(text):
    """A text for C++: what is no plain letter stands in the file as it is, which is UTF-8."""
    out = ''
    for char in text:
        out += '\\' + char if char in '"\\' else f'\\{ord(char):03o}' if ord(char) < 32 or ord(char) == 127 else char
    # ??= and the like were once other characters.
    return '"' + out.replace('??', '?\\?') + '"'


def window(look, template, *, name, serial, network, examples=None):
    """Main.qml. The slider, and what stands under the plot, are the template's own."""
    lines = []
    readings = [row for row in look.placed if row.becomes not in CONTROLS]
    controls = [row for row in look.placed if row.becomes in CONTROLS]
    shows = readings or look.listed or any(row.becomes == 'slider' for row in controls)
    count = len(look.placed) + len(look.listed)
    of = re.sub(r'\s+', ' ', look.device.values.visible(name)) if name else 'the device'
    began = (f'began with {count} {"Field" if count == 1 else "Fields"} of {of}' if count else f'shows all that {of} has')
    if examples:
        controls_used = [*controls, 'button']
    else:
        controls_used = controls
    put = lines.append
    put(f'// Your window. It {began}; every line is yours to change.')
    if look.writing:
        put('// Nothing is written to the device until a control is used.')
    if look.listed:
        put('pragma ComponentBehavior: Bound // the lines of the list know the window')
    put('import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Layouts\nimport Telemetry')
    if examples:
        put('import "Rules.js" as Rules')
    # Room for the plot under many controls too.
    height = 600 + 20 * min(6, max(0, len(controls) - 4))
    put(f'\nTelemetryWindow {{\n    id: window\n    width: 900; height: {height}; visible: true')
    put(f'    minimumWidth: {480 if count or look.curves else 640}; minimumHeight: content.implicitHeight + 2 * Type.sectionSpacing')
    put('    title: Device.deviceName || Qt.application.name')
    declared = list(dict.fromkeys([*look.placed, *([examples.row, *examples.compared] if examples else [])]))
    if declared:
        put('')
    for row in declared:
        put(f'    TelemetryField {{ id: {row.id}; session: Device; path: {quoted(row.path)} }}')
    if examples:
        put('    Calculation { id: calculation; session: Device }')
    if controls_used:
        put('    property var last: null // what was used last: the line under the controls says what became of it')
    if readings and controls or look.listed and look.curves:
        put('    readonly property bool wide: width > Type.bodyPixels * 50 // room for two things side by side')
    if shows:
        put(SHOWN.rstrip('\n'))
    if readings:
        put(READING.rstrip('\n'))
    put('\n    ColumnLayout {\n        id: content\n        anchors { fill: parent; margins: Type.sectionSpacing }\n        spacing: Type.sectionSpacing\n')
    links = '' if not serial else '; links: [Device.serial]' + ('' if network else '; network: false')
    put('        TelemetryConnectionBar { session: Device; Layout.fillWidth: true' + links + ' }')
    both = readings and controls
    if both:
        put('        GridLayout {\n            columns: window.wide ? 2 : 1\n            columnSpacing: 3 * Type.sectionSpacing; '
            'rowSpacing: Type.sectionSpacing')
    depth = 3 if both else 2
    if readings:
        put(indented('Flow {\n    spacing: Type.sectionSpacing\n    Layout.fillWidth: true'
                     + ('; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop' if both else ''), depth).rstrip('\n'))
        for row in readings:
            put(indented(f'    Reading {{ name: {quoted(row.name)}; field: {row.id}; text: {shown(row)} }}', depth).rstrip('\n'))
        put(indented('}', depth).rstrip('\n'))
    if controls:
        put(indented(grid(controls, template, both), depth).rstrip('\n'))
    if both:
        put('        }')
    if examples:
        row = examples.row
        put('        RowLayout {\n            spacing: Type.sectionSpacing\n            Button {\n'
            f'                text: {quoted(examples.button)}\n'
            f'                enabled: {row.id}.{"writable" if examples.changes else "available"}\n'
            f'                onClicked: {{ window.last = calculation; calculation.{"more" if examples.changes else "read"}() }}\n            }}\n'
            f'            Label {{ text: Rules.compared({", ".join(each.id + ".value" for each in examples.compared)}) }}\n        }}')
    if controls_used:
        said = ('window.last === calculation ? calculation.said : ' if examples else '') + 'window.last ? window.last.writeOutcomeText : ""'
        put(f'        Label {{\n            text: {said}\n            wrapMode: Text.Wrap; Layout.fillWidth: true\n        }}')
    put(indented(below(look), 2).rstrip('\n'))
    # What the template has under its pages. The page of the files is left to the person: a description does not say whether
    # the device has any.
    under = re.search(r'^        StackLayout \{\n.*?^        \}\n(.*?)^    \}\n', template, re.M | re.S)
    if not under:
        raise ValueError('The template changed at its pages in Main.qml; update the creator')
    if under[1]:
        log = 'TelemetryLogPanel { log: Device.log;'
        lines_under = under[1].rstrip('\n')
        if log in lines_under and least_height(readings, controls, look, examples) > SCREEN:
            lines_under = lines_under.replace('        ' + log, '        // Folded, for the window is full: its one line says the last event, and a click opens it.\n        '
                                              + log + ' folded: true;', 1)
        put(lines_under)
    put('    }\n}')
    return '\n'.join(lines) + '\n'


# What a window may need at least, as wide as it opens: a screen of 768 pixels has a bar and a title too.
SCREEN = 700


def least_height(readings, controls, look, examples):
    """How high a window of 900 pixels is at least with the log open, in the pixels of a usual font: 16 between its parts."""
    if readings and controls:
        top = max(68 * math.ceil(len(readings) / 2) - 16, 29 * len(controls) - 5)
    else:
        top = 68 * math.ceil(len(readings) / 5) - 16 if readings else 29 * (math.ceil(len(controls) / 2) if len(controls) > 4 else len(controls)) - 5
    parts = [24, *([top] if readings or controls else []), *([24] if examples else []), *([17] if controls or examples else []),
             *([186] if look.curves or not look.placed or look.listed else [0]), 185]
    return sum(parts) + 16 * (len(parts) + 1)


SHOWN = '''
    // What a Field says, with its unit. digits: so many after the point; -1: four in all, for the device does not say how
    // fine the number is; without it, as the device writes it. held: a number in its place.
    function shown(field, digits, held) {
        const number = held ?? field.value
        const text = digits === undefined || number === undefined ? field.text
            : number.toFixed(digits >= 0 ? digits : Math.max(0, Math.min(9, 3 - Math.floor(Math.log10(Math.abs(number) || 1)))))
        return text === "" ? "\u2013" : field.unit ? text + " " + field.unit : text
    }
'''
READING = '''
    component Reading: Column {
        id: reading
        required property string name
        required property TelemetryField field
        required property string text
        width: Math.max(implicitWidth, Type.bodyPixels * 11) // so that a digit more does not move the next one
        Label { text: reading.name; color: Theme.textSecondary }
        Label {
            text: reading.text; font.pointSize: Type.heading * 2
            color: reading.field.status === Telemetry.Ok ? Theme.textPrimary : Theme.textMuted // quiet: it is not read now
        }
    }
'''


def shown(row, *held):
    digits = [] if not row.real and not held else [str(row.digits if row.digits is not None else -1)]
    return f'window.shown({", ".join([row.id, *digits, *held])})'


def grid(controls, template, beside):
    """The controls one under another, each with its name; many in two columns."""
    many = len(controls) > 4 and not beside
    lines = ['GridLayout {', f'    columns: {"window.width > Type.bodyPixels * 50 ? 6 : 3" if many else 3}',
             '    columnSpacing: Type.sectionSpacing', '    Layout.fillWidth: true'
             + ('; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop' if beside else '')]
    for row in controls:
        lines.append(f'\n    Label {{ text: {quoted(row.name)} }}')
        lines.append(indented({'slider': slider, 'entry': entry, 'check': check, 'list': names}[row.becomes](row, template), 1).rstrip('\n'))
    return '\n'.join([*lines, '}'])


def slider(row, template):
    """The template's own, so that what it learns the made programs have too."""
    text = block(template, 'Slider {')
    text = replaced(text, ('id: slider\n', f'id: {row.id}Slider\n', 1), ('stepSize: 0.5;', f'stepSize: {row.step};', 1), where='Main.qml')
    # A step such as 0.1 is no number that the device's 32 bits and QML's 64 write alike.
    exact = all(Fraction(each).denominator & (Fraction(each).denominator - 1) == 0 for each in (row.step, row.low))
    if not exact:
        little = format((Decimal(row.step) / 100).normalize(), 'f')
        text = replaced(text, ('held !== limit.wanted)', f'Math.abs(held - limit.wanted) > {little})', 1), where='Main.qml')
    text = re.sub(r'\blimit\b', row.id, re.sub(r'\blast = ', 'window.last = ', text))
    beside = f'Label {{\n    text: {shown(row, row.id + "Slider.held")}\n    horizontalAlignment: Text.AlignRight\n' \
             '    Layout.preferredWidth: Type.bodyPixels * 7\n}'
    return text[:-1] + f'    Layout.fillWidth: true\n    Accessible.name: {quoted(row.name)}\n}}\n' + beside


def entry(row, _):
    own, name = row.id + 'Entry', row.id
    return f'''RowLayout {{
    Layout.columnSpan: 2
    TextField {{
        id: {own}
        property bool typed // what stands in it is the person's, until Enter sends it or the field is left
        enabled: {name}.writable && {name}.text !== ""
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        Binding on text {{ when: !{own}.typed && !{name}.writing; value: {name}.text; restoreMode: Binding.RestoreNone }}
        onTextEdited: typed = true
        onAccepted: {{ window.last = {name}; {name}.write(text); typed = false }}
        onActiveFocusChanged: if (!activeFocus) typed = false
        Layout.preferredWidth: Type.bodyPixels * 11
        Accessible.name: {quoted(row.name)}
    }}
    Label {{ text: {name}.unit }}
}}'''


def check(row, _):
    return f'''CheckBox {{
    checked: {row.id}.wanted ?? false
    enabled: {row.id}.writable && {row.id}.value !== undefined
    onToggled: {{ window.last = {row.id}; {row.id}.write(checked) }}
    Layout.columnSpan: 2
    Accessible.name: {quoted(row.name)}
}}'''


def names(row, _):
    codes = [code for code, _ in row.names]
    straight = codes == list(range(len(codes)))
    listed = '[' + ', '.join(quoted(name) for _, name in row.names) + ']'
    return '\n'.join(('ComboBox {', f'    model: {listed}',
                      *([] if straight else [f'    readonly property var codes: {codes} // what the device calls each of them']),
                      f'    currentIndex: {row.id + ".wanted ?? -1" if straight else f"codes.indexOf({row.id}.wanted)"}',
                      f'    enabled: {row.id}.writable && {row.id}.value !== undefined',
                      f'    onActivated: {{ window.last = {row.id}; {row.id}.write(currentText) }}',
                      '    Layout.preferredWidth: Type.bodyPixels * 11', '    Layout.columnSpan: 2',
                      f'    Accessible.name: {quoted(row.name)}', '}'))


def below(look):
    """The plot, the list of the other Fields, or all the device has."""
    # What fills the rest of the window, and is not less than this high.
    fill = 'Layout.fillWidth: true; Layout.fillHeight: true'
    high = '; Layout.preferredHeight: Type.bodyPixels * 14'
    if not look.placed and not look.listed and not look.curves:
        return (f'RowLayout {{\n    spacing: Type.sectionSpacing\n    {fill}{high}\n'
                f'    EndpointTreePanel {{ provider: Device.provider; Layout.preferredWidth: 2; {fill} }}\n'
                f'    EndpointPanel {{ provider: Device.provider; Layout.preferredWidth: 3; {fill} }}\n}}')
    plot = f'TelemetryPlot {{ session: Device; paths: [{", ".join(quoted(row.path) for row in look.curves)}]; {fill}{high} }}'
    if not look.listed:
        return plot if look.curves else 'Item { Layout.fillHeight: true }'
    rows = []
    for row in look.listed:
        digits = '' if not row.real else f', digits: {row.digits if row.digits is not None else -1}'
        rows.append(f'            {{ path: {quoted(row.path)}{digits} }}')
    width = ('Layout.preferredWidth: Type.bodyPixels * 19; Layout.fillWidth: !window.wide; Layout.fillHeight: true; '
             'Layout.preferredHeight: Type.bodyPixels * 9' if look.curves else fill + high)
    return (('GridLayout {\n    columns: window.wide ? 2 : 1\n    columnSpacing: Type.sectionSpacing; rowSpacing: Type.sectionSpacing\n'
             f'    {plot}\n' if look.curves else 'RowLayout {\n') +
            '    // The other Fields, to read.\n    ListView {\n        clip: true\n        model: [\n' + ',\n'.join(rows) +
            f'\n        ]\n        ScrollBar.vertical: ScrollBar {{}}\n        {width}\n' + LINE + '    }\n}')


LINE = '''        delegate: RowLayout {
            id: line
            required property var modelData
            width: ListView.view.width - Type.sectionSpacing
            height: Type.rowHeight
            TelemetryField { id: one; session: Device; path: line.modelData.path }
            Label { text: line.modelData.path; color: Theme.textSecondary; elide: Text.ElideLeft; Layout.fillWidth: true }
            Label { text: window.shown(one, line.modelData.digits); color: one.status === Telemetry.Ok ? Theme.textPrimary : Theme.textMuted }
        }
'''


def connection(template, *, writing, network, serial, first, address=None, port=None, serial_port=None, baud=None):
    """Device.qml. first: network or serial, the way it begins with."""
    changes = []
    if not writing:
        changes.append(('allowChanges: true\n', 'allowChanges: false // it only shows values and calls nothing\n', 1))
    lines = ''
    if network and (address or port):
        lines += '    ' + '; '.join(([f'host: {quoted(address)}'] if address else []) + ([f'port: {port}'] if port else [])) + '\n'
    if serial:
        inside = '; '.join(([f'portName: {quoted(serial_port)}'] if serial_port else []) + [f'baudRate: {baud or 115200}'])
        changes.append(('import Telemetry\n', 'import Telemetry\nimport Telemetry.Serial\n', 1))
        lines += f'    readonly property SerialLink serial: SerialLink {{ {inside} }}\n'
        if first == 'serial':
            lines += '    link: serial // begins with the serial port\n'
    changes.append(('    reconnectInterval: 2000\n', '    reconnectInterval: 2000\n' + lines, 1))
    return replaced(template, *changes, where='Device.qml')


def cmake(template, *, serial, examples):
    """CMakeLists.txt, where the program's own name is in already."""
    changes = []
    if not examples:
        changes += [('    RESOURCES Rules.js\n', '', 1), ('    SOURCES Heating.cpp Heating.hpp\n', '', 1)]
    else:
        changes += [('Heating.cpp Heating.hpp', 'Calculation.cpp Calculation.hpp', 1)]
    if not serial:
        changes += [('COMPONENTS qml qml_serial)', 'COMPONENTS qml)', 1), (' TelemetryUX::qml_serial)', ')', 1)]
    return replaced(template, *changes, where='CMakeLists.txt')
