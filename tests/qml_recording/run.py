#!/usr/bin/env python3
"""A recorder and a plot of what it wrote, from QML, over installed packages and a
device in the test. MIT."""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import ROOT, Installed

with Installed(__doc__) as check:
    check.build('check', HERE)
    # The page that has them all has every property they have.
    page = (ROOT / 'doc/QmlElements.md').read_text(encoding='utf8')
    said = set(re.findall(r'`(\w+)(?:\([^`]*\))?`', page))
    for types in sorted(p for p in check.prefix['ux'].rglob('*.qmltypes') if p.parent.name in ('Telemetry', 'Recording')):
        for part in types.read_text(encoding='utf8').split('Component {')[1:]:
            name = re.search(r'"Telemetry(?:\.Recording)?/(Telemetry\w+) 1\.0"', part)
            if not name or name[1] in ('TelemetryCall', 'TelemetryTraces', 'TelemetryCurve', 'TelemetryHistoryTraces'):
                continue
            missing = [each for each in re.findall(r'Property \{[^}]*?name: "(\w+)"', part, re.S) if each not in said]
            if missing or name[1] not in page:
                raise RuntimeError(f'doc/QmlElements.md says nothing of {name[1]}: {missing}')
    for element in sorted(p for p in check.prefix['ux'].rglob('Telemetry*.qml') if p.parent.name in ('Telemetry', 'Recording')):
        names = re.findall(r'^    (?:default |readonly |required )*property [\w<>.]+ (\w+)', element.read_text(encoding='utf8'), re.M)
        missing = [each for each in names if each not in said]
        if missing or element.stem not in page:
            raise RuntimeError(f'doc/QmlElements.md says nothing of {element.stem}: {missing}')
    # And the other way: what the page says of an element is still there. Each
    # name in the first cell of a row of its tables is a member of an installed
    # type, a root-level declaration of a public file, or a type itself.
    members = set()
    for types in sorted(p for p in check.prefix['ux'].rglob('*.qmltypes') if p.parent.name in ('Telemetry', 'Recording')):
        text = types.read_text(encoding='utf8')
        members |= set(re.findall(r'(?:Property|Method|Signal|Enum) \{[^}]*?name: "(\w+)"', text, re.S))
        members |= set(re.findall(r'"Telemetry(?:\.Recording)?/(\w+) 1\.0"', text))
        members |= set(re.findall(r'^\s+"(\w+)",?$', text, re.M))
    for element in sorted(p for p in check.prefix['ux'].rglob('*.qml') if p.parent.name in ('Telemetry', 'Recording')):
        text = element.read_text(encoding='utf8')
        members |= {element.stem, *re.findall(r'^    (?:default |readonly |required )*(?:property [\w<>.]+|signal|function) (\w+)', text, re.M)}
    # Telemetry.Serial is not built here (it needs Qt SerialPort): its header says.
    header = (ROOT / 'lib/qml/Telemetry/Serial/SerialLink.hpp').read_text(encoding='utf8')
    members |= {name for pair in re.findall(r'Q_PROPERTY\([\w:<>]+ (\w+)|Q_INVOKABLE [\w:<>]+ (\w+)', header)
                for name in pair if name}
    gone = []
    for row in page.splitlines():
        cell = re.match(r'\| (`[^|]*`) \|', row)
        for name in re.findall(r'`(\w+)(?:\([^`]*\))?`', cell[1]) if cell else []:
            if name not in members:
                gone.append(name)
    if gone:
        raise RuntimeError(f'doc/QmlElements.md documents what no installed type has any more: {sorted(set(gone))}')
    # Each scenario by itself: with the sanitizers all of them take minutes, which a quick machine
    # just had time for.
    check.run_scenarios('check', 'telemetry_qml_recording_check', 'Qml recording', 624, timeout=400)
