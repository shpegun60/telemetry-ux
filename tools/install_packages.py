#!/usr/bin/env python3
"""Build and install the two packages a Qt program of one's own needs: Telemetry
SDK and Telemetry UX, from their checkouts, into one directory. MIT.

    python telemetry-ux/tools/install_packages.py --qt C:/Qt/6.12.0/mingw_64 --output installed

gives installed/sdk and installed/ux, what tools/create_project.py and
CMAKE_PREFIX_PATH take. cmake, ninja and the compiler of the Qt kit are found on
PATH. The builds are removed once they are installed."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import time


UX = Path(__file__).absolute().parents[1]
# What examples/qt_device, examples/qml_session and examples/qt_connection link.
SDK_COMPONENTS = ('device', 'qt_device_server', 'qt_connection')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--qt', required=True, type=Path, help='the Qt 6.12 kit: the directory with its bin and lib')
    parser.add_argument('--output', required=True, type=Path, help='a new directory for sdk/ and ux/')
    parser.add_argument('--sdk-source', type=Path, default=UX.parent / 'telemetry-sdk',
                        help='the telemetry-sdk checkout (beside this one)')
    args = parser.parse_args(argv)
    output, qt, sdk = args.output.absolute(), args.qt.absolute(), args.sdk_source.absolute()
    if output.exists():
        parser.error('--output must not exist: nothing is overwritten')
    if not any((qt / lib / 'cmake/Qt6/Qt6Config.cmake').is_file() for lib in ('lib', 'lib64')):
        parser.error('--qt holds no lib/cmake/Qt6: it is a kit, as C:/Qt/6.12.0/mingw_64')
    if not (sdk / 'cmake/Modules.cmake').is_file():
        parser.error('No telemetry-sdk checkout at ' + str(sdk) + ': clone it there or give --sdk-source')
    for tool in ('cmake', 'ninja'):
        if not shutil.which(tool):
            parser.error(tool + ' is not on PATH; with the Qt installer it is in <Qt>/Tools')
    environment = dict(os.environ)
    environment['PATH'] = str(qt / 'bin') + os.pathsep + environment.get('PATH', '')
    for name, source, options, prefixes in (
            ('sdk', sdk, ['-DTELEMETRY_COMPONENTS=' + ';'.join(SDK_COMPONENTS)], [qt]),
            ('ux', UX, ['-DTELEMETRY_UX_BUILD_QT_CONNECTION=ON'], [output / 'sdk', qt])):
        began = time.monotonic()
        build = output / ('build-' + name)
        for command in (
                ['cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                 '-DCMAKE_PREFIX_PATH=' + ';'.join(path.as_posix() for path in prefixes),
                 '-DCMAKE_INSTALL_PREFIX=' + (output / name).as_posix(), *options],
                ['cmake', '--build', build, '--target', 'install']):
            result = subprocess.run([str(part) for part in command], env=environment)
            if result.returncode:
                raise SystemExit('Not installed: ' + name + '; its build is left in ' + str(build))
        shutil.rmtree(build)
        print(f'Installed {output / name} in {time.monotonic() - began:.0f} s', flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
