#!/usr/bin/env python3
"""The programs that tools/create_project.py makes for a device: each is said beforehand, made, built by its own
preset without a warning, and started with a check inside (made/inside.cpp) that works every control against a device
with a value of every kind. Over the installed packages; no board, no window on the desktop. MIT."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
sys.path.insert(0, str(HERE.parents[1] / 'tools'))
from installed import ROOT, SUFFIX, Installed
import device_program

CREATOR = ROOT / 'tools/create_project.py'
MOTOR = ['motor/' + name for name in ('Speed', 'Target', 'Gain', 'Offset', 'Poles', 'Total', 'Mode', 'Enabled', 'Temperature', 'Ramp',
                                      'Position', 'Trim')]
WORKS = ['Heating/limit', 'pump/limit', 'Heating/Setpoint', *(each for each in MOTOR if each.split('/')[1] not in ('Speed', 'Temperature', 'Position'))]
STATE = ['state/' + name for name in ('Ready', 'Mode', 'Phase', 'Total', 'Voltage')]
BANKS = [f'bank/{bank}/{name}' for bank in ('first', 'second', 'third', 'fourth', 'fifth', 'sixth')
         for name in ('CurrentA', 'CurrentB', 'CurrentC', 'CurrentN', 'Turns', 'Mode', 'Voltage', 'Ready')]
# Name, device, what is asked for, and what each Field is to become; the names of those that are not called by the last
# part of their path.
CASES = {
    'Room': ('training', ['--allow-writing', '--connection', 'network', 'serial', '--examples'],
             {'room/Temperature': 'number', 'room/Limit': 'slider'}, {}),
    'Motor-1': ('kinds', ['--fields', *MOTOR, '--allow-writing', '--serial-port', 'COM99', '--baud', '921600', '--only-this-firmware', '--examples'],
                dict(zip(MOTOR, 'number slider slider entry slider entry list check number list number slider'.split())), {}),
    'Shows': ('kinds', ['--fields', *MOTOR, '--connection', 'network', '--address', '192.0.2.7', '--port', '5000', '--examples'],
              dict(zip(MOTOR, 'number number number number number number word word number word number number'.split())), {}),
    'Alike': ('kinds', ['--fields', 'motor/Mode', 'state/Mode', 'motor/Total', 'state/Total', 'pid/Config', '\u043c\u0435\u0440\u0435\u0436\u0430/\u041d\u0430\u043f\u0440\u0443\u0433\u0430',
                        'signals/Samples', 'signals/Table[1][2]', '--allow-writing', '--connection', 'serial', '--serial-port', 'COM98',
                        '--plot', 'pid/Config.kp', 'signals/Level', 'signals/Samples[4]', '--only-this-firmware'],
              {'motor/Mode': 'list', 'state/Mode': 'word', 'motor/Total': 'entry', 'state/Total': 'number', 'pid/Config.kp': 'slider',
               'pid/Config.on': 'check', 'pid/Config.limit': 'entry', 'pid/Config.limits.low': 'entry', 'pid/Config.limits.high': 'entry',
               'pid/Config.taps': 'nothing', '\u043c\u0435\u0440\u0435\u0436\u0430/\u041d\u0430\u043f\u0440\u0443\u0433\u0430': 'number', 'signals/Samples': 'nothing', 'signals/Table[1][2]': 'number',
               'signals/Level': 'curve', 'signals/Samples[4]': 'curve'},
              {**{path: path for path in ('motor/Mode', 'state/Mode', 'motor/Total', 'state/Total')},
               'pid/Config.limits.low': 'limits.low', 'pid/Config.limits.high': 'limits.high'}),
    'Many': ('kinds', ['--fields', *MOTOR, '--list', *STATE, *BANKS, '--allow-writing', '--connection', 'network'],
             {**dict(zip(MOTOR, 'number slider slider entry slider entry list check number list number slider'.split())),
              **dict.fromkeys((*STATE, *BANKS), 'line')}, {}),
    # The first is called as the class and the Field of the template are: Heating, and limit.
    'Works': ('kinds', ['--allow-writing', '--examples', '--fields', *WORKS, '--plot', '--connection', 'network'],
              dict(zip(WORKS, 'slider slider slider slider slider entry slider entry list check list slider'.split())),
              {'Heating/limit': 'Heating/limit', 'pump/limit': 'pump/limit'}),
    'Tree': ('kinds', ['--allow-writing', '--fields', '--connection', 'network'], {}, {}),
}


def words_of_qt(qt):
    """Every property, function and signal in small letters that the elements of a made window have."""
    known = {}
    for file in ('QtQuick', 'QtQuick/Templates', 'QtQuick/Layouts', 'QML'):
        text = (qt / 'qml' / file / 'plugins.qmltypes').read_text(encoding='utf8')
        for block in re.split(r'\n    Component \{', text)[1:]:
            name = re.search(r'\bname: "([^"]+)"', block)[1]
            own = known.setdefault(name, {'before': None, 'called': set(), 'words': set()})
            before, called = re.search(r'\bprototype: "([^"]+)"', block), re.search(r'exports: \[(.*?)\]', block, re.S)
            own['before'] = own['before'] or before and before[1]
            own['called'] |= set(re.findall(r'"([\w.]+/\w+) [\d.]+"', called[1])) if called else set()
            own['words'] |= set(re.findall(r'(?:Property|Method|Signal) \{\s*name: "([^"]+)"', block))
    words = set()
    for wanted in ('QtQuick/Column', 'QtQuick/Flow', 'QtQuick/ListView', 'QtQuick/Text', 'QtQuick.Templates/Slider', 'QtQuick.Templates/ComboBox',
                   'QtQuick.Templates/CheckBox', 'QtQuick.Templates/TextField', 'QtQuick.Templates/Label', 'QtQuick.Templates/Button',
                   'QtQuick.Templates/ScrollBar', 'QtQuick.Templates/ApplicationWindow', 'QtQuick.Layouts/RowLayout',
                   'QtQuick.Layouts/ColumnLayout', 'QtQuick.Layouts/GridLayout'):
        at = next(name for name, own in known.items() if wanted in own['called'])
        while at in known:
            words |= known[at]['words']
            at = known[at]['before']
    return {word for word in words if re.fullmatch('[a-z]+', word)}


def ask(name, *options):
    result = subprocess.run([sys.executable, '-B', str(CREATOR), '--target', 'qt-device', '--json', '--name', name, *map(str, options)],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding='utf8')
    if result.stderr:
        raise RuntimeError(result.stderr)
    return result.returncode, json.loads(result.stdout)


def ours(said):
    """What CMake said, without its warnings about an add-on that this Qt was installed without: those are Qt's own."""
    blocks = re.split(r'(?=^CMake Warning)', said, flags=re.M)
    return blocks[0] + ''.join(block if not re.search(r'but it set Qt6\w+_FOUND to FALSE', block) else ''.join(block.partition('\n--')[1:])
                               for block in blocks[1:])


def tree(folder):
    return {path.relative_to(folder).as_posix(): path.read_bytes() if path.is_file() else None for path in folder.rglob('*')}


def by_itself(check, program):
    """Started as a person starts it, it shows its window and says nothing."""
    running = subprocess.Popen([str(program)], cwd=program.parent, env=check.environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        said, _ = running.communicate(timeout=3)
    except subprocess.TimeoutExpired:
        running.kill()
        said, _ = running.communicate()
        # A Debug build's own words, and the ones of the platform without a screen about a window's least size.
        lines = [line for line in said.decode('utf8', 'replace').splitlines()
                 if line and not line.startswith(('QML debugging is enabled.', 'This plugin does not support propagateSizeHints'))]
        if not lines:
            return
    raise RuntimeError(f'{program.name}, started by itself, ended or said: ' + said.decode('utf8', 'replace'))


def made(check, name, description, libraries):
    device, options, becomes, called = CASES[name]
    # A space in a folder's name is fine, also on Windows.
    work = check.out / 'made here'
    folder = work / name
    asked = [*libraries, '--output', folder, *([] if device == 'training' else ['--description', description, '--device-name', 'Motor drive']), *options]
    before = tree(check.out)
    status, plan = ask(name, *asked, '--plan')
    if tree(check.out) != before:
        raise RuntimeError(name + ': the plan wrote something')
    facts = plan['facts']
    if status or plan['state'] != 'ready' or facts['problems']:
        raise RuntimeError(name + ': the plan: ' + json.dumps(plan, indent=2))
    if {row['path']: row['becomes'] for row in facts['fields']} != becomes:
        raise RuntimeError(name + ': the Fields become ' + json.dumps(facts['fields'], indent=2))
    status, answer = ask(name, *asked)
    facts.pop('problems')
    if status or answer['state'] != 'created' or answer['facts'] != facts:
        raise RuntimeError(name + ': made is not what was planned: ' + json.dumps(answer, indent=2))
    files = tree(folder)
    if sorted(path for path, data in files.items() if data is not None) != facts['files']:
        raise RuntimeError(name + ': the files are ' + ', '.join(sorted(files)))
    if [each.name for each in work.iterdir() if each.name.startswith('.')]:
        raise RuntimeError(name + ': something was left beside the folder')
    if name == 'Tree':
        # As it comes from git, and with no presets of ours: --here writes the one file, and the program builds with it.
        for file in ('CMakePresets.json', 'CMakeUserPresets.json'):
            (folder / file).unlink()
        kept = tree(folder)
        written = subprocess.run([sys.executable, '-I', str(CREATOR), '--here', str(folder), *map(str, libraries)], stdout=subprocess.PIPE, encoding='utf8')
        now = tree(folder)
        if written.returncode or now.pop('CMakeUserPresets.json', None) is None or now != kept:
            raise RuntimeError('--here: ' + written.stdout + ', '.join(sorted(now)))
    said = ours(check.run(name + '-configure', [check.cmake, '--preset', 'here', '-DCMAKE_PROJECT_INCLUDE=' + (HERE / 'made/inside.cmake').as_posix(),
                                           '-DCMAKE_CXX_COMPILER=' + Path(check.cxx).as_posix(), *check.program_flags], cwd=folder))
    said += check.run(name + '-build', [check.cmake, '--build', '--preset', 'here', '--parallel', '2'], cwd=folder)
    # Nor has the editor of Qt Creator anything to underline.
    said += check.run(name + '-lint', [check.cmake, '--build', '--preset', 'here', '--target', 'all_qmllint'], cwd=folder)
    if re.search('warning', said, re.I):
        raise RuntimeError(name + ' does not build without a warning:\n' + said[-4000:])
    given = dict(zip(options, options[1:]))
    ways = [way for way in ('network', 'serial') if '--connection' not in options or way in options]
    held = work / (name + '.json')
    for row in facts['fields']:
        row['name'] = called.get(row['path'], re.split(r'[/.]', row['path'])[-1])
    held.write_text(json.dumps({**facts, 'module': name.replace('-', '_'), 'device': device, 'writing': '--allow-writing' in options,
                                'only': '--only-this-firmware' in options, 'connection': ways,
                                'first': 'serial' if '--serial-port' in options else 'network',
                                **({'serialPort': given['--serial-port']} if '--serial-port' in options else {}),
                                **({'address': given['--address'], 'port': int(given['--port'])} if '--address' in options else {})}), encoding='utf8')
    program = folder / 'build' / (name.lower() + SUFFIX)
    by_itself(check, program)
    check.environment['MADE_PLAN'] = str(held)
    try:
        return check.checks('Made program', check.run(name + '-run', [program], 180))
    finally:
        del check.environment['MADE_PLAN']


def main():
    only = [each for each in sys.argv[1:] if each in CASES]
    sys.argv[1:] = [each for each in sys.argv[1:] if each not in CASES]
    with Installed(__doc__) as check:
        # The packages may be sanitized, and then the programs are too.
        check.program_flags = ['-DCMAKE_CXX_FLAGS_DEBUG' + flag[flag.index('='):] for flag in check.flags if flag.startswith('-DCMAKE_CXX_FLAGS_RELEASE=')]
        lacking = words_of_qt(check.prefix['qt']) - device_program.WORDS
        if lacking:
            raise RuntimeError('An id could be a word of a Qt element: ' + ', '.join(sorted(lacking)))
        check.build('device', HERE / 'made')
        description, training = check.out / 'descriptor.bin', check.out / 'training.bin'
        check.run('describe', [check.out / 'device' / ('telemetry_made_device' + SUFFIX), description, training])
        for file, held in ((training, ROOT / 'examples/training_device/descriptor.bin'), (description, ROOT / 'tests/project_starter/device.bin')):
            if file.read_bytes() != held.read_bytes():
                raise RuntimeError(f'{held.relative_to(ROOT)} is not what the device says of itself now. It is written anew from: {file}')
        libraries = ['--sdk-prefix', check.prefix['sdk'], '--ux-prefix', check.prefix['ux'], '--qt-prefix', check.prefix['qt']]
        count = sum(made(check, name, description, libraries) for name in only or CASES)
        check.passed('Made programs', count, 1 if only else 500)
        if not only:
            # The programs are some 100 MB each; what they said is kept.
            shutil.rmtree(check.out / 'made here', ignore_errors=True)


if __name__ == '__main__':
    main()
