#!/usr/bin/env python3
"""A recorder and a plot of what it wrote, from QML, over installed packages and a
device in the test. MIT."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CHECKS = 75


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('--build-dir', '--sdk-prefix', '--ux-prefix', '--qt-prefix'):
        parser.add_argument(name, required=True, type=Path)
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--ninja', default='ninja')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    out, sdk, ux, qt = (p.resolve() for p in (args.build_dir, args.sdk_prefix, args.ux_prefix, args.qt_prefix))
    if any(out == base or base in out.parents or out in base.parents for base in (ROOT, sdk, ux, qt)):
        parser.error('--build-dir must be outside the sources and the installed prefixes')
    if out.exists() and any(out.iterdir()):
        parser.error('--build-dir must be new or empty')
    out.mkdir(parents=True, exist_ok=True)
    cxx, cmake, ninja = (str(Path(shutil.which(tool) or tool).absolute()) for tool in (args.cxx, args.cmake, args.ninja))
    environment = dict(os.environ, QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1')
    for name in ('QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QUICK_CONTROLS_STYLE', 'QT_LOGGING_RULES'):
        environment.pop(name, None)
    environment['PATH'] = os.pathsep.join((str(Path(cxx).parent), str(qt / 'bin'), environment.get('PATH', '')))
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
    report = {'passed': False, 'commands': []}

    def run(name, command, timeout=900):
        result = subprocess.run([str(part) for part in command], env=environment, encoding='utf8', errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        (out / (name + '.log')).write_text(result.stdout, encoding='utf8')
        report['commands'].append({'name': name, 'returncode': result.returncode})
        print(f'{name}: {result.returncode}', flush=True)
        if result.returncode:
            raise RuntimeError(f'{name} failed:\n{result.stdout[-8000:]}')
        return result.stdout

    common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + cxx, '-DCMAKE_MAKE_PROGRAM=' + ninja,
              '-DCMAKE_PREFIX_PATH=' + ';'.join(map(str, (sdk, ux, qt))), '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',
              '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF']
    if args.sanitize:
        common += ['-DCMAKE_CXX_FLAGS_RELEASE=-O1 -g -DNDEBUG -fsanitize=address,undefined '
                   '-fno-sanitize-recover=all -fno-omit-frame-pointer']
    try:
        run('configure', [cmake, '-S', HERE, '-B', out / 'check', *common])
        run('build', [cmake, '--build', out / 'check', '--parallel', '2'])
        commands = (out / 'check/compile_commands.json').read_text(encoding='utf8').replace('\\\\', '/')
        if (ROOT / 'lib').as_posix() in commands:
            raise RuntimeError('The check reads the library from its sources, not from the installed package')
        # The page that has them all has every property they have.
        page = (ROOT / 'doc/QmlElements.md').read_text(encoding='utf8')
        said = set(re.findall(r'`(\w+)(?:\([^`]*\))?`', page))
        for types in sorted(p for p in ux.rglob('*.qmltypes') if p.parent.name in ('Telemetry', 'Recording')):
            for part in types.read_text(encoding='utf8').split('Component {')[1:]:
                name = re.search(r'"Telemetry(?:\.Recording)?/(Telemetry\w+) 1\.0"', part)
                if not name or name[1] in ('TelemetryCall', 'TelemetryTraces', 'TelemetryCurve'):
                    continue
                missing = [each for each in re.findall(r'Property \{[^}]*?name: "(\w+)"', part, re.S) if each not in said]
                if missing or name[1] not in page:
                    raise RuntimeError(f'doc/QmlElements.md says nothing of {name[1]}: {missing}')
        for element in sorted(p for p in ux.rglob('Telemetry*.qml') if p.parent.name in ('Telemetry', 'Recording')):
            names = re.findall(r'^    (?:default |readonly |required )*property [\w<>.]+ (\w+)', element.read_text(encoding='utf8'), re.M)
            missing = [each for each in names if each not in said]
            if missing or element.stem not in page:
                raise RuntimeError(f'doc/QmlElements.md says nothing of {element.stem}: {missing}')
        suffix = '.exe' if os.name == 'nt' else ''
        text = run('check-run', [out / 'check' / ('telemetry_qml_recording_check' + suffix)], 180)
        found = re.search(r'Qml recording checks=(\d+) warnings=(\d+)', text)
        if not found or int(found[1]) < CHECKS or int(found[2]):
            raise RuntimeError('The window did not reach its checks without a warning:\n' + text[-4000:])
        report['checks'] = int(found[1])
        report['passed'] = True
    except BaseException as error:
        report['error'] = str(error)
        raise
    finally:
        (out / 'summary.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(f"Qml recording: {report['checks']} checks passed")


if __name__ == '__main__':
    main()
