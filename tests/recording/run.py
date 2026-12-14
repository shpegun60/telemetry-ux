#!/usr/bin/env python3
"""Recordings over the installed package: exact values written and read back, a
writer that cannot keep up, a disk that fails, files that are not recordings. MIT."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('--build-dir', '--ux-prefix', '--qt-prefix'):
        parser.add_argument(name, required=True, type=Path)
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--ninja', default='ninja')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    out, ux, qt = (p.resolve() for p in (args.build_dir, args.ux_prefix, args.qt_prefix))
    if any(out == base or base in out.parents or out in base.parents for base in (ROOT, ux, qt)):
        parser.error('--build-dir must be outside the sources and the installed prefixes')
    if out.exists() and any(out.iterdir()):
        parser.error('--build-dir must be new or empty')
    out.mkdir(parents=True, exist_ok=True)
    cxx, cmake, ninja = (str(Path(shutil.which(tool) or tool).absolute()) for tool in (args.cxx, args.cmake, args.ninja))
    environment = dict(os.environ, QT_FORCE_STDERR_LOGGING='1')
    environment['PATH'] = os.pathsep.join((str(Path(cxx).parent), str(qt / 'bin'), environment.get('PATH', '')))
    report = {'passed': False, 'checks': {}}

    def run(name, command, cwd=out, timeout=900):
        result = subprocess.run([str(part) for part in command], cwd=cwd, env=environment, encoding='utf8', errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        (out / (name + '.log')).write_text(result.stdout, encoding='utf8')
        print(f'{name}: {result.returncode}', flush=True)
        if result.returncode:
            raise RuntimeError(f'{name} failed:\n{result.stdout[-8000:]}')
        return result.stdout

    flags = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + cxx, '-DCMAKE_MAKE_PROGRAM=' + ninja,
             '-DCMAKE_PREFIX_PATH=' + ';'.join(map(str, (ux, qt))), '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',
             '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF']
    if args.sanitize:
        flags += ['-DCMAKE_CXX_FLAGS_RELEASE=-O1 -g -DNDEBUG -fsanitize=address,undefined '
                  '-fno-sanitize-recover=all -fno-omit-frame-pointer']
    try:
        run('configure', [cmake, '-S', HERE, '-B', out / 'build', *flags])
        run('build', [cmake, '--build', out / 'build', '--parallel', '2'])
        commands = (out / 'build/compile_commands.json').read_text(encoding='utf8').replace('\\\\', '/')
        if (ROOT / 'lib').as_posix() in commands:
            raise RuntimeError('The check reads the library from its sources, not from the installed package')
        # It knows no device and no window: a program without them records too.
        for header in (ux / 'include/Telemetry/Recording' / name for name in ('LocalPath.hpp', 'RecordingStore.hpp', 'RecordingHistory.hpp')):
            names = re.findall(r'#include\s*<([^>]+)>', header.read_text(encoding='utf8'))
            if any(re.match(r'(client|integration|telemetry|QtQml|QtQuick|QtGui|Telemetry/UX)/', name) for name in names):
                raise RuntimeError(header.name + ' names the SDK or QML')
        suffix = '.exe' if os.name == 'nt' else ''
        for name in ('store', 'history'):
            work = out / ('run-' + name)
            work.mkdir()
            report['checks'][name] = run(name, [out / 'build' / ('recording_' + name + suffix)], cwd=work).strip().splitlines()[-1:]
        report['passed'] = True
    except BaseException as error:
        report['error'] = str(error)
        raise
    finally:
        (out / 'summary.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print('Recording: store and history checks passed')


if __name__ == '__main__':
    main()
