"""tools/create_project.py about a device of one's own, without building anything: each state of STATES brought about and
held to the table in doc/ProjectStarter.md, a failure of the disk at each file, the folders, --here, the names and what
each Field becomes. device.bin describes the device of tests/qt_device/made/Kinds.hpp. MIT."""
import contextlib
import errno
import importlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names


ROOT = Path(__file__).absolute().parents[2]
DEVICE = Path(__file__).absolute().parent / 'device.bin'
MOTOR = ('motor/Speed', 'motor/Target', 'motor/Mode', 'motor/Enabled', 'motor/Temperature')
WHOLE = tuple('motor/' + name for name in ('Speed', 'Target', 'Gain', 'Offset', 'Poles', 'Total', 'Mode', 'Enabled', 'Temperature', 'Ramp', 'Position', 'Trim'))
WINDOWS = os.name == 'nt'


def tree(folder):
    return {path.relative_to(folder).as_posix(): path.read_bytes() if path.is_file() else None for path in sorted(folder.rglob('*'))}


def table():
    """What the document says of every state: its facts by name, and an example of them."""
    text = (ROOT / 'doc/ProjectStarter.md').read_text(encoding='utf8')
    rows = re.findall(r'^\| `([a-z-]+)` \| (.+?) \| `(\{.*\})` \|$', text, re.M)
    said = {state: (set(re.findall(r'`(\w+)`', facts)), json.loads(example)) for state, facts, example in rows}
    whole = {state: json.loads(block) for state, block in re.findall(r'^<!-- (\w+) -->\n```json\n(.*?)^```$', text, re.M | re.S)}
    return said, whole


def package(folder, name, version='', *files):
    place = folder / 'lib/cmake' / name
    place.mkdir(parents=True)
    (place / (name + 'Config.cmake')).write_text('# Package discovery fixture only\n', encoding='utf8')
    if version:
        (place / (name + 'ConfigVersion.cmake')).write_text(f'set(PACKAGE_VERSION "{version}")\n', encoding='utf8')
    for file in files:
        (place / file).write_text('# Package discovery fixture only\n', encoding='utf8')
    return folder


def controls(check, producer, output, codegen):
    output.mkdir()
    # As it is carried along: the creator, its template, and telemetry_codegen beside it. Nothing else of the SDK.
    shutil.copytree(codegen, producer / 'tools/telemetry_codegen', ignore=shutil.ignore_patterns('__pycache__'))
    creator = producer / 'tools/create_project.py'
    sys.path.insert(0, str(producer / 'tools'))
    module = importlib.import_module('create_project')
    program = importlib.import_module('device_program')
    seen = {}

    def answered(result, text):
        answer = json.loads(text)
        state, facts = answer['state'], answer['facts']
        check(set(answer) == {'state', 'facts', 'detail'} and answer['detail'], 'An answer is a state, facts and words: ' + text)
        check(state in module.STATES, 'A state of the list: ' + state)
        good = state == 'created' or state == 'ready' and not facts['problems']
        check(result == (0 if good else 1), f'{state} ends with {result}')
        for problem in facts.get('problems', []) or [{'state': state, **facts}]:
            seen.setdefault(problem['state'], []).append({key: value for key, value in problem.items() if key not in ('state', 'detail', 'problems')})
        return state, facts

    def ask(*options, target=True):
        """In this process, so that the disk can fail."""
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            result = module.main([*(['--target', 'qt-device'] if target else []), '--json', *map(str, options)])
        return answered(result, said.getvalue())

    def problems(facts):
        return [problem['state'] for problem in facts['problems']]

    @contextlib.contextmanager
    def instead(**names):
        old = {name: getattr(module, name) for name in names}
        for name, value in names.items():
            setattr(module, name, value)
        try:
            yield
        finally:
            for name, value in old.items():
                setattr(module, name, value)

    qt = package(output / 'qt', 'Qt6', '6.12.0')
    for add_on in ('Qt6SerialPort', 'Qt6CanvasPainter'):
        package(qt, add_on)
    libraries = output / 'libraries'
    package(libraries / 'sdk', 'Telemetry', '1.99.0')
    ux = package(libraries / 'ux', 'TelemetryUX', '1.99.0', 'TelemetryProgram.cmake', 'TelemetryUXQmlSerialTargets.cmake') / 'lib/cmake/TelemetryUX'
    (ux / 'TelemetryUXConfig.cmake').write_text('NEEDS core QT Core Qml Quick QuickControls2 CanvasPainter\n', encoding='utf8')
    noted = libraries / 'installed.json'
    noted.write_text(json.dumps({'format': 1, 'qt': qt.as_posix()}), encoding='utf8')
    own = ('--libraries', libraries, '--description', DEVICE, '--device-name', 'Motor drive')
    projects = output / 'projects'
    projects.mkdir()

    # --- A plan says it all and writes nothing; what is made is what it said.
    folder = projects / 'MotorDrive'
    asked = (*own, '--output', folder, '--fields', *MOTOR, 'signals/Samples', '--allow-writing', '--serial-port', 'COM6')
    before = tree(output)
    state, plan = ask(*asked, '--plan')
    check(tree(output) == before, 'A plan writes nothing')
    check(state == 'ready' and plan['problems'] == [] and plan['name'] == 'MotorDrive', 'A plan without a name takes the device\'s')
    check(plan['libraries'] == {'folder': str(libraries), 'sdk': '1.99.0', 'ux': '1.99.0', 'serial': True, 'canvasPainter': True,
                                'qt': '6.12.0', 'qtFolder': str(qt)}, 'What the libraries are')
    check((plan['commands'], plan['services'], plan['inCpp']['signals']) == (2, 1, 'signals_'), 'What is not taken, and what C++ calls otherwise')
    state, made = ask(*asked)
    check(state == 'created' and {key: value for key, value in plan.items() if key != 'problems'} == made, 'Made is what was planned')
    check(sorted(path for path, data in tree(folder).items() if data is not None) == made['files'] and len(made['files']) == 7,
          'The files are the ones told: ' + str(made['files']))
    first = tree(folder)
    # What the plan calls "the same by hand" gives the same, started as another program starts it.
    shutil.rmtree(folder)
    check(made['command'][0] == 'create_project.py', 'The command begins with the script')
    result = subprocess.run([sys.executable, '-I', str(creator), *made['command'][1:], '--json'], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            encoding='utf8', cwd=output)
    check(not result.stderr and answered(result.returncode, result.stdout)[0] == 'created' and tree(folder) == first, 'The command makes the same')
    result = subprocess.run([sys.executable, '-B', str(creator), '--target', 'qt-device', *map(str, asked), '--plan'], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, cwd=output, env={**os.environ, 'PYTHONIOENCODING': 'ascii'})
    check(result.returncode == 1 and b'motor/Target: slider from 0 to 3000, in rpm, on the plot' in result.stdout and b'In the way:' in result.stdout
          and not result.stderr, 'A person is told the same, on any console: ' + result.stdout.decode('ascii') + result.stderr.decode('ascii', 'replace'))

    # --- Everything that is in the way, at once; making stops at any of it.
    broken = output / 'broken'
    package(broken / 'sdk', 'Telemetry', '1.0.0')
    package(broken / 'ux', 'TelemetryUX', '1.99.0', 'TelemetryProgram.cmake')
    bare = package(output / 'bare-qt', 'Qt6', '6.5.0')
    wrong = ('--libraries', broken, '--qt-prefix', bare, '--description', DEVICE, '--fields', 'motor/Sped', *(f'bank/first/{name}' for name in (
        'CurrentA', 'CurrentB', 'CurrentC', 'CurrentN', 'Turns', 'Mode', 'Voltage', 'Ready')), 'motor/Speed', 'motor/Target', 'motor/Gain', 'motor/Trim',
        'motor/Poles', '--output', folder)
    before = tree(output)
    state, facts = ask(*wrong, '--name', 'Test', '--plan')
    check(state == 'ready' and problems(facts) == ['name-taken', 'no-such-field', 'too-many-fields', 'library-older', 'library-without-serial', 'library-older'],
          'Everything at once: ' + str(problems(facts)))
    state, facts = ask(*wrong, '--name', 'MotorDrive')
    check(state == 'folder-there' and problems(facts)[0] == 'folder-there' and len(facts['problems']) == 6 and facts['count'] == 7 and facts['program'],
          'Making says the first, and all of them beside it')
    check(tree(output) == before, 'Nothing was made')

    # --- Names.
    for name, why, other in (('', 'empty', 'MotorDrive'), ('2motor', 'digit', 'Motor2'), ('my motor', 'letters', 'MyMotor'), ('m' * 65, 'long', 'M' + 'm' * 39),
                             ('CON', 'windows', 'CONPanel'), ('\u043c\u043e\u0442\u043e\u0440', 'letters', 'Motor'), ('\u2603', 'letters', 'MotorDrive'), ('_a', 'letters', 'A')):
        _, facts = ask(*own, '--name', name, '--output', projects, '--plan')
        check(problems(facts) == ['bad-name'] and (facts['problems'][0]['why'], facts['problems'][0]['propose']) == (why, other),
              f'{name!r} is no name: {facts["problems"]}')
    for name, by, other in (('Test', 'cmake', 'TestPanel'), ('qt', 'qt', 'QtPanel'), ('Telemetry', 'telemetry', 'TelemetryPanel')):
        _, facts = ask(*own, '--name', name, '--output', projects / name, '--plan')
        check(problems(facts) == ['name-taken'] and (facts['problems'][0]['by'], facts['problems'][0]['propose']) == (by, other), name + ' is taken')
    for device, name in (('Motor drive', 'MotorDrive'), ('\u0414\u0432\u0438\u0433\u0443\u043d 2', 'Dvyhun2'), ('3-phase meter', 'PhaseMeter3'), ('Test', 'TestPanel'), ('7', 'Device7'),
                         ('\u2603', 'MyDevice'), ('', 'MyDevice'), ('h7s', 'H7s')):
        state, facts = ask('--libraries', libraries, '--description', DEVICE, *(['--device-name', device] if device else []), '--plan')
        check(facts['name'] == name and not facts['problems'] and 'folder' not in facts, f'A program for {device!r} is {facts["name"]}')
    # A device that saved who it is beside its description need not be named.
    saved = output / 'saved'
    saved.mkdir()
    shutil.copy(DEVICE, saved / 'descriptor.bin')
    texts = b''.join(struct.pack('<H', len(text)) + text for text in (b'MD-1', b'Pump stand', b'P', b'2.1.0'))
    (saved / 'identity.bin').write_bytes(struct.pack('<4s4H', b'TID1', 1, 0, 12 + len(texts), 4) + texts)
    check(ask('--description', saved / 'descriptor.bin', '--plan')[1]['name'] == 'PumpStand', 'The name comes from identity.bin beside the file')

    # As the template itself is called, in small letters and with more behind it.
    for name in ('thermostat', 'thermostat2', 'Thermostat'):
        for chosen in ((), own[2:]):
            _, facts = ask(*chosen, '--name', name, '--output', projects / name, '--plan')
            check(facts.get('name') == name and not facts.get('problems'), name + ' is a name like another')

    # --- Folders.
    empty = projects / 'Empty'
    empty.mkdir()
    # Somebody stands in it, as in a terminal: it cannot be taken away and made anew.
    result = subprocess.run([sys.executable, '-I', str(creator), '--target', 'qt-device', *map(str, own), '--name', 'Empty', '--output', '.', '--json'],
                            stdout=subprocess.PIPE, encoding='utf8', cwd=empty)
    check(answered(result.returncode, result.stdout)[0] == 'created' and len(list(empty.iterdir())) == 7, 'An empty folder is taken')
    state, facts = ask(*own, '--name', 'Pump', '--output', projects / 'my pumps' / 'deep' / 'Pump')
    check(state == 'created', 'A space in the name, and folders that are not there yet')
    notes = projects / 'Notes'
    (notes / 'old').mkdir(parents=True)
    for number in range(3):
        (notes / 'old' / f'{number}.txt').write_text('mine\n', encoding='utf8')
    (projects / 'Notes2').mkdir()
    state, facts = ask(*own, '--name', 'Notes', '--output', notes)
    check(state == 'folder-there' and (facts['count'], facts['program'], facts['propose']) == (3, False, 'Notes3'), 'A folder with something else in it')
    state, facts = ask(*own, '--name', 'Notes', '--output', notes / 'old' / '1.txt')
    check(state == 'folder-there' and facts['count'] == 1, 'A file stands there')
    letters = output / '\u041f\u0440\u043e\u0454\u043a\u0442\u0438'
    windows = module.plain_letters
    with instead(plain_letters=lambda path: windows(path, True)):
        state, facts = ask(*own, '--name', 'Pump', '--output', letters / 'Pump')
    check(state == 'folder-letters' and facts['part'] == letters.name and facts['propose'].endswith(':\\Projects') and not letters.exists(), 'Other letters')
    check(ask(*own, '--name', 'Pump', '--output', projects / '..' / 'Pump')[0] == 'refused', 'A way out of the folder')
    if WINDOWS:
        # As a person types it: the system does not tell them apart, and the program gets the names that are there.
        state, facts = ask(*own, '--name', 'Pump', '--output', str(projects / 'my pumps').upper() + '\\Pump', '--plan')
        check(not facts['problems'] and facts['folder'] == str(projects / 'my pumps' / 'Pump'), 'A folder typed in capitals')
        away = next((letter + ':' for letter in 'ZYXWVUTSRQPONM' if not Path(letter + ':\\').exists()), None)
        if away:
            _, facts = ask(*own, '--name', 'Pump', '--output', away + '\\Projects\\Pump', '--plan')
            check(problems(facts) == ['refused'] and away in facts['problems'][0]['detail'], 'A drive that is not connected')
    check(module.leads_elsewhere(os.stat_result((0o120777,) + (0,) * 9)), 'A link leads elsewhere')

    class Kept:
        st_mode, st_file_attributes, st_reparse_tag = 0o40777, 0x410, 0x9000601A  # a folder of OneDrive's

    class Junction(Kept):
        st_reparse_tag = 0xA0000003
    check(not module.leads_elsewhere(Kept) and module.leads_elsewhere(Junction), 'A folder that OneDrive keeps is where it stands, a junction is not')
    shut = projects / 'Shut'
    shut.mkdir()
    really = WINDOWS or os.geteuid() != 0
    if WINDOWS:
        rights = lambda *what: subprocess.run(['icacls', str(shut), *what], stdout=subprocess.DEVNULL, check=True)
        rights('/deny', '*S-1-1-0:(WD,AD)')
    else:
        shut.chmod(0o555)
    try:
        with instead(**({} if really else {'may_write': lambda folder, **only: False})):
            before = tree(shut)
            state, facts = ask(*own, '--name', 'Pump', '--output', shut / 'Pump', '--plan')
            check(problems(facts) == ['not-permitted'] and facts['problems'][0]['folder'] == str(shut), 'Not permitted, said beforehand')
            check(ask(*own, '--name', 'Pump', '--output', shut / 'Pump')[0] == 'not-permitted' and tree(shut) == before, 'Not permitted, and nothing made')
        if really:
            # It comes to that only while the files are written.
            with instead(may_write=lambda folder, **only: True):
                state, facts = ask(*own, '--name', 'Pump', '--output', shut / 'Pump')
            check(state == 'not-permitted' and facts['left'] == [] and tree(shut) == before, 'Not permitted after all')
    finally:
        rights('/remove:d', '*S-1-1-0') if WINDOWS else shut.chmod(0o755)

    # An empty folder that this person may write, in one that they may not: it is taken, as the plan says.
    if really:
        own_folder = shut / 'Own'
        own_folder.mkdir()
        rights('/deny', '*S-1-1-0:(WD,AD)') if WINDOWS else shut.chmod(0o555)
        try:
            _, facts = ask(*own, '--name', 'Own', '--output', own_folder, '--plan')
            check(facts['problems'] == [], 'Nothing is in the way of an empty folder of their own')
            state, facts = ask(*own, '--name', 'Own', '--output', own_folder)
            check(state == 'created' and len(list(own_folder.iterdir())) == 7 and [each.name for each in shut.iterdir()] == ['Own'], 'Made as planned: ' + state)
        finally:
            rights('/remove:d', '*S-1-1-0') if WINDOWS else shut.chmod(0o755)

    # Where folders may be made and no files, as Windows has it for everybody on C:\, a new program is a new folder.
    if WINDOWS:
        rights('/deny', '*S-1-1-0:(WD)')
        try:
            _, facts = ask(*own, '--name', 'Beside', '--output', shut / 'Beside', '--plan')
            check(facts['problems'] == [], 'Nothing is in the way of a new folder where files may not be made: ' + str(facts['problems']))
            state, _ = ask(*own, '--name', 'Beside', '--output', shut / 'Beside')
            check(state == 'created' and sorted(each.name for each in shut.iterdir()) == ['Beside', 'Own'], 'It is made: ' + state)
        finally:
            rights('/remove:d', '*S-1-1-0')
        rights('/deny', '*S-1-1-0:(AD)')
        try:
            _, facts = ask(*own, '--name', 'Pump', '--output', shut / 'Pump', '--plan')
            check(problems(facts) == ['not-permitted'], 'And where files may be made and no folders, it is not permitted')
        finally:
            rights('/remove:d', '*S-1-1-0')
        # The folder that it proposes itself, on this computer's own drive: a plan writes nothing.
        import ctypes
        if ctypes.windll.shell32.IsUserAnAdmin():
            print('Skipped: a plan for C:\\Projects as an ordinary user, for this runs with the rights of an administrator')
        else:
            drive = os.environ.get('SystemDrive', 'C:') + '\\Projects\\'
            name = next(name for name in ('Pump', 'Pump9871', 'Pump9872') if not os.path.exists(drive + name))
            _, facts = ask(*own, '--name', name, '--output', drive + name, '--plan')
            check(facts['problems'] == [] and not os.path.exists(drive + name), f'An ordinary user may make {drive}{name}: ' + str(facts['problems']))

    # Somebody else's file comes to be there just before ours: theirs stays, and ours are taken away.
    really_moved = module.move
    theirs = projects / 'Shared'
    theirs.mkdir()

    def overtaken(source, target):
        if target.name == 'Main.qml':
            target.write_bytes(b'theirs')
        return really_moved(source, target)
    with instead(move=overtaken):
        state, facts = ask(*own, '--name', 'Shared', '--output', theirs)
    check(state == 'failed' and facts['left'] == [] and tree(theirs) == {'Main.qml': b'theirs'}, 'A file that is not ours stays: ' + str(sorted(tree(theirs))))

    # --- The disk fails at each file in turn, and at each move: nothing is left, and what was there stays.
    really_written, really_moved = module.write, module.move

    def failing(at, name, error):
        count = [0]
        real = {'write': really_written, 'move': really_moved}[name]

        def step(*given):
            count[0] += 1
            if count[0] == at:
                if name == 'write':
                    given[0].write_bytes(given[1][:10])
                raise error
            return real(*given)
        return {name: step}, count
    full, broken_disk = OSError(errno.ENOSPC, 'No space left on device'), OSError(errno.EIO, 'Input/output error')
    for target, fresh in ((projects / 'new' / 'deeper' / 'Pump', True), (projects / 'Waiting', False)):
        if not fresh:
            target.mkdir()
        before = tree(projects)
        for name in ('write', 'move'):
            at = 1
            while True:
                error = full if at % 2 else broken_disk
                names, count = failing(at, name, error)
                with instead(**names):
                    state, facts = ask(*own, '--name', 'Pump', '--output', target, '--only-this-firmware', '--examples', '--fields', *MOTOR)
                if state == 'created':
                    check(at == count[0] + 1 and at == {'write': 12, 'move': 2 if fresh else 12}[name], f'Failed at each {name} once: {at - 1}')
                    shutil.rmtree(projects / 'new' if fresh else target)
                    if not fresh:
                        target.mkdir()
                    break
                check(state == ('disk-full' if at % 2 else 'failed') and facts['left'] == [] and tree(projects) == before,
                      f'{name} {at} failed: {state}, left {facts["left"]}, ' + str(set(tree(projects)) ^ set(before)))
                at += 1
        # What cannot be taken away again is named.
        with instead(**failing(3, 'write', broken_disk)[0], shutil=type('Stuck', (), {'rmtree': staticmethod(lambda *a, **k: None), 'disk_usage': shutil.disk_usage})):
            state, facts = ask(*own, '--name', 'Pump', '--output', target)
        left = set(tree(projects)) - set(before)
        check(state == 'failed' and left and all(any(path.startswith(Path(each).relative_to(projects).as_posix()) or Path(each).relative_to(projects).as_posix().startswith(path)
                                                     for each in facts['left']) for path in left), 'What is left is named: ' + str(facts['left']))
        for each in facts['left']:
            shutil.rmtree(each, ignore_errors=True)
        check(tree(projects) == before, 'All of it was named')
    with instead(shutil=type('Full', (), {'rmtree': shutil.rmtree, 'disk_usage': staticmethod(lambda path: type('Usage', (), {'free': 100}))})):
        _, facts = ask(*own, '--name', 'Pump', '--output', projects / 'Pump', '--plan')
        check(problems(facts) == ['disk-full'] and facts['problems'][0]['need'] > facts['problems'][0]['free'] == 100, 'A full disk is seen beforehand')

    # --- The description.
    data = DEVICE.read_bytes()
    for name, bytes_, why in (('text', b'hello, this is no description at all', 'not-one'), ('cut', data[:-7], 'damaged'),
                              ('newer', data[:4] + struct.pack('<HH', 4, 0) + data[8:], 'newer'), ('older', data[:4] + struct.pack('<HH', 3, 0) + data[8:], 'older'),
                              ('gone', None, 'unread')):
        file = output / (name + '.bin')
        if bytes_:
            file.write_bytes(bytes_)
        _, facts = ask('--description', file, '--fields', 'motor/Speed', '--name', 'Pump', '--output', projects / 'Pump', '--plan')
        check(facts['files'] == [] and 'fields' not in facts, 'What it would be made of is not known')
        check(problems(facts) == ['not-a-description'] and facts['problems'][0]['why'] == why and facts['problems'][0]['file'] == str(file), 'No description: ' + name)
    _, facts = ask(*own, '--fields', 'motor/Speed', 'motor/Sped', 'motor', 'pid/Config.kd', 'signals/Samples[128]', 'system/Restart', 'system/Twice', '--plan')
    check(facts['problems'][0]['paths'] == ['motor/Sped', 'motor', 'pid/Config.kd', 'signals/Samples[128]', 'system/Restart', 'system/Twice'] and
          [row.get('why') for row in facts['fields']] == [None, 'absent', 'absent', 'absent', 'absent', 'command', 'service'], 'All that it does not have')
    _, facts = ask(*own, '--plot', *(f'bank/{bank}/{name}' for bank in ('first', 'second', 'third', 'fourth', 'fifth') for name in ('CurrentA', 'CurrentB', 'CurrentC', 'CurrentN')), '--plan')
    check(problems(facts) == ['too-many-fields'] and (facts['problems'][0]['option'], facts['problems'][0]['count'], facts['problems'][0]['most']) == ('--plot', 20, 16), 'Sixteen curves')

    # --- The libraries.
    check(ask('--name', 'A', '--output', projects / 'A', '--libraries', output / 'nowhere')[0] == 'no-library', 'No such folder')
    noted.rename(output / 'installed.json')
    _, facts = ask(*own, '--plan')
    check(problems(facts) == ['no-library'] and facts['problems'][0]['library'] == 'Qt6', 'Which Qt, nobody says')
    _, facts = ask(*own, '--qt-prefix', qt, '--plan')
    check(facts['problems'] == [], 'Said beside --libraries')
    (output / 'installed.json').rename(noted)
    # Written by the installer of before, which kept the way as it was typed.
    whole = noted.read_bytes()
    noted.write_text(json.dumps({'format': 1, 'qt': (libraries / '..' / 'qt').as_posix()}), encoding='utf8')
    _, facts = ask(*own, '--plan')
    check(facts['problems'] == [] and facts['libraries']['qtFolder'] == str(qt), 'A Qt folder with .. in it')
    noted.write_bytes(whole)
    poor = package(output / 'poor-qt', 'Qt6', '6.12.0')
    _, facts = ask(*own, '--qt-prefix', poor, '--plan')
    check([problem['library'] for problem in facts['problems']] == ['Qt6CanvasPainter', 'Qt6SerialPort'], 'Both add-ons that are missing')
    _, facts = ask(*own, '--qt-prefix', poor, '--connection', 'network', '--plan')
    check([problem['library'] for problem in facts['problems']] == ['Qt6CanvasPainter'], 'A program for the network needs no serial port')
    with instead(ROOT=output / 'elsewhere'):
        try:
            module.codegen(None)
        except module.Refused as refused:
            check(refused.state == 'no-library' and refused.facts['library'] == 'telemetry_codegen', 'Nothing that reads a description')
        else:
            check(False, 'telemetry_codegen was found where it is not')

    # As a person says it from where they stand; and one reason for two folders is said once.
    result = subprocess.run([sys.executable, '-I', str(creator), '--target', 'qt-device', '--libraries', '../libraries', '--description', '../saved/descriptor.bin',
                             '--name', 'Pump', '--output', 'Pump', '--plan', '--json'], stdout=subprocess.PIPE, encoding='utf8', cwd=projects)
    state, facts = answered(result.returncode, result.stdout)
    check(not facts['problems'] and facts['libraries']['folder'] == str(libraries) and str(libraries) in facts['command'], 'Folders as they are seen from here')
    state, facts = ask('--name', 'Pump', '--output', projects / 'Pump', '--sdk-prefix', output / 'a;b', '--ux-prefix', output / 'a;b', '--qt-prefix', qt, '--plan')
    check(len(facts['problems']) == len({problem['detail'] for problem in facts['problems']}), 'Nothing is said twice')

    # --- --here: a program from git, without this computer's folders.
    taken = projects / 'FromGit'
    shutil.copytree(folder, taken)
    whole = (taken / 'CMakeUserPresets.json').read_bytes()
    (taken / 'CMakeUserPresets.json').unlink()
    before = tree(taken)
    state, facts = ask('--here', taken, '--libraries', libraries, '--plan', target=False)
    check(state == 'ready' and not facts['problems'] and tree(taken) == before and facts['files'] == ['CMakeUserPresets.json'] and facts['leftOutOfGit'], 'What it would write')
    state, facts = ask('--here', taken, '--libraries', libraries, target=False)
    check(state == 'created' and facts['preset'] == 'here' and tree(taken) == {**before, 'CMakeUserPresets.json': whole}, 'The file a new program gets, and no other')
    (taken / 'CMakeUserPresets.json').write_bytes(b'mine')
    before = tree(taken)
    check(ask('--here', taken, '--libraries', libraries, target=False)[0] == 'already-there' and tree(taken) == before, 'One that is there stays')
    (taken / 'CMakeUserPresets.json').unlink()
    (taken / 'CMakePresets.json').write_text(json.dumps({'version': 6, 'configurePresets': [{'name': 'here'}, {'name': 'release'}]}), encoding='utf8')
    (taken / '.gitignore').unlink()
    state, facts = ask('--here', taken, '--libraries', libraries, target=False)
    own_presets = json.loads((taken / 'CMakeUserPresets.json').read_text(encoding='utf8'))['configurePresets'][0]
    check(facts['preset'] == own_presets['name'] == 'here-now' and 'inherits' not in own_presets and own_presets['generator'] == 'Ninja' and
          own_presets['binaryDir'] == '${sourceDir}/build' and own_presets['cacheVariables']['CMAKE_BUILD_TYPE'] == 'Debug' and
          own_presets['displayName'] == 'MotorDrive on this computer' and not facts['leftOutOfGit'], 'A program with presets of its own')
    state, facts = ask('--here', notes, '--libraries', libraries, target=False)
    check(state == 'not-a-program' and facts['folder'] == str(notes) and not (notes / 'CMakeUserPresets.json').exists(), 'A folder that is no program')
    (taken / 'CMakeUserPresets.json').unlink()
    before = tree(taken)
    check(ask('--here', taken, target=False)[0] == 'refused' and tree(taken) == before, 'It needs to know the folders')
    with instead(**failing(1, 'write', full)[0]):
        state, facts = ask('--here', taken, '--libraries', libraries, target=False)
    check(state == 'disk-full' and facts['left'] == [] and tree(taken) == before, 'A full disk leaves nothing')

    # --- What each becomes, and how it is called.
    device = program.Device(data, producer / 'tools/telemetry_codegen')

    def look(*fields, writing=True, **more):
        return program.Look(device, fields, writing=writing, **more)
    names = {row.path: (row.id, row.name) for row in look('motor/Position', 'motor/Enabled', 'motor/Speed', 'bank/first/CurrentA', 'bank/second/CurrentA', 'pid/Config.limits.low',
                                                          'pid/Shown.limits.low', 'signals/Samples[3]', '\u043c\u0435\u0440\u0435\u0436\u0430/\u041d\u0430\u043f\u0440\u0443\u0433\u0430').rows}
    check(names == {'motor/Position': ('positionField', 'Position'), 'motor/Enabled': ('enabledField', 'Enabled'), 'motor/Speed': ('speed', 'Speed'),
                    'bank/first/CurrentA': ('firstCurrentA', 'first/CurrentA'), 'bank/second/CurrentA': ('secondCurrentA', 'second/CurrentA'),
                    'pid/Config.limits.low': ('configLimitsLow', 'Config.limits.low'), 'pid/Shown.limits.low': ('shownLimitsLow', 'Shown.limits.low'),
                    'signals/Samples[3]': ('samples3', 'Samples[3]'), '\u043c\u0435\u0440\u0435\u0436\u0430/\u041d\u0430\u043f\u0440\u0443\u0433\u0430': ('napruha', '\u041d\u0430\u043f\u0440\u0443\u0433\u0430')}, 'Names: ' + str(names))
    for word in ('PIDGain', 'DC', 'Kp', 'speed_max', '3V3', 'value', 'Signals', 'while', 'last', 'Now'):
        expected = {'PIDGain': 'pidGain', 'DC': 'dc', 'Kp': 'kp', 'speed_max': 'speedMax', '3V3': 'n3V3', 'value': 'valueField', 'Signals': 'signalsField',
                    'while': 'whileField', 'last': 'lastField', 'Now': 'nowField'}[word]
        row = program.Row('group/' + word, code=10)
        some = look()
        row.choose(False)
        some.name([row])
        check(row.id == expected, f'{word} is {row.id}')
    # The class of the examples is made of the template's Heating, which has a Field limit: neither word is changed in a path or a name.
    heating = (producer / 'examples/qt_device/Heating.cpp').read_text(encoding='utf8').replace('\r\n', '\n')
    for paths, words in ((('Heating/Setpoint',), '"Setpoint: 0.5 more"'), (('Heating/limit', 'pump/limit'), '"Heating/limit: 0.5 more"'),
                         (('pump/limit', 'Heating/limit'), '"pump/limit: 0.5 more"')):
        text = program.Examples(look(*paths)).cpp(heating)
        check(f'->endpoint("{paths[0]}");' in text and f'add({words}, "Calculation")' in text and 'void Calculation::more()' in text and
              not re.search(r'warmer|room/|Half a degree|Heating\b(?!/)', text), f'The example about {paths[0]}:\n{text}')
    # A window that would not fit a screen with the log open has it folded, and says so at the line.
    template = (producer / 'examples/qt_device/Main.qml').read_text(encoding='utf8').replace('\r\n', '\n')
    for fields, writing, folded in ((MOTOR, True, False), (WHOLE, True, True), (WHOLE, False, False)):
        text = program.window(look(*fields, writing=writing), template, name='', serial=False, network=True)
        line = next(line for line in text.splitlines() if 'TelemetryLogPanel {' in line)
        before = text.splitlines()[text.splitlines().index(line) - 1]
        check(('folded: true' in line) == folded and before.strip().startswith('//') == folded, f'{len(fields)} Fields: {before}\n{line}')
    check([row.plot for row in look('motor/Speed', 'motor/Target', 'motor/Temperature', 'motor/Mode').rows] == [True, True, False, False], 'One unit goes together')
    check([row.path for row in look('motor/Total', 'motor/Poles').curves] == ['motor/Total'] and not look('motor/Mode').curves, 'Without a unit the first alone; no number, no plot')
    check(not look('motor/Speed', curves=()).curves, 'None, where none is asked for')
    text = program.window(look('motor/Speed', writing=False), (producer / 'examples/qt_device/Main.qml').read_text(encoding='utf8').replace('\r\n', '\n'),
                          name='Evil\n*/ "name"', serial=False, network=True)
    check('of Evil\\u000a*/ "name"; every' in text.splitlines()[0], 'A name of any letters stays in its line: ' + text.splitlines()[0])
    # What the template has under its pages, the made window has too.
    template = (producer / 'examples/qt_device/Main.qml').read_text(encoding='utf8').replace('\r\n', '\n')
    under = '        Label { text: "one more" }\n'
    pages = re.search(r'^        StackLayout \{\n.*?^        \}\n', template, re.M | re.S)[0]
    text = program.window(look('motor/Speed', writing=False), template.replace(pages, pages + under), name='', serial=False, network=True)
    check(text.endswith('fillHeight: true; Layout.preferredHeight: Type.bodyPixels * 14 }\n' + under + template.split(pages)[1]), 'The lines under the pages of the template')
    check('TelemetryLogPanel { log: Device.log;' in template.split(pages)[1], 'The log is one of them')

    # --- The options, and the table of the document.
    for wrong, word in ((('--connection', 'network', '--serial-port', 'COM6'), '--serial-port'), (('--connection', 'serial', '--address', 'a'), '--address'),
                        (('--port', '0'), '--port'), (('--baud', '0'), '--baud'), (('--connection', 'usb'), 'usb'), (('--sdk-package', 'x'), '--sdk-package')):
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            module.main(['--target', 'qt-device', '--name', 'A', '--output', str(projects / 'A'), '--json', *wrong])
        check(json.loads(said.getvalue())['state'] == 'refused' and word in json.loads(said.getvalue())['detail'], 'Refused: ' + ' '.join(wrong))
    said = io.StringIO()
    with contextlib.redirect_stdout(said):
        module.main(['--target', 'dynamic-qml', '--name', 'A', '--output', str(projects / 'A'), '--json', '--plan'])
    check(json.loads(said.getvalue())['state'] == 'refused', 'A plan is for a program for a device')
    check(not (projects / 'A').exists(), 'None of them made anything')
    seen.setdefault('refused', [{}])
    documented, whole = table()
    check(set(documented) | set(whole) == set(module.STATES), 'The document has every state: ' + str(set(documented) | set(whole)) + ' of ' + str(module.STATES))
    check(set(seen) == set(module.STATES), 'Each state was brought about: ' + str(set(module.STATES) - set(seen)))
    for state, (named, example) in documented.items():
        check(set(example) <= named, f'{state}: the example has {set(example) - named}, which the table does not name')
        for facts in seen[state]:
            check(set(facts) <= named, f'{state}: the answer has {set(facts) - named}, which the table does not name')
        check(any(set(facts) >= set(example) for facts in seen[state]), f'{state}: no answer has all of {set(example)}: {seen[state]}')
    check(set(whole['ready']['facts']) == set(plan) and set(whole['created']['facts']) >= set(made), 'What a plan and an answer have: ' + str(set(plan) ^ set(whole['ready']['facts'])))
    becomes = re.findall(r'^\| `(\w+)` \|', (ROOT / 'doc/ProjectStarter.md').read_text(encoding='utf8').split('<!-- becomes -->')[1].split('\n\n')[1], re.M)
    check(tuple(becomes[1:]) == program.BECOMES, 'The document has every one: ' + str(becomes))
    return sorted(seen)
