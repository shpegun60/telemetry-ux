#!/usr/bin/env python3
"""Build and install the two packages a Qt program of one's own needs: Telemetry
SDK and Telemetry UX, from their checkouts, into one directory. MIT.

    python telemetry-ux/tools/install_packages.py --qt C:/Qt/6.12.0/mingw_64 --output installed

gives installed/sdk and installed/ux, what tools/create_project.py and
CMAKE_PREFIX_PATH take, installed/training-device, a thermostat to connect to
until there is a board (examples/training_device), and installed/installed.json, which says
what is in there and with which Qt it was built: create_project.py --libraries installed.
Beside it installed-files.json lists every file that was put there with its SHA-256, so that who replaces them later
takes no file away that somebody else put between them. cmake, ninja and the compiler of the Qt kit are found on
PATH. The builds are removed once they are installed.

For a program that also records (Telemetry.Recording) or talks over a serial port
(Telemetry.Serial), as the one of the 15-minute page may, add
--recording-and-serial and a COBS checkout (git clone https://github.com/shpegun60/cobs),
which the serial transport is built from:

    python telemetry-ux/tools/install_packages.py --qt C:/Qt/6.12.0/mingw_64 --output installed --recording-and-serial --cobs-root cobs

--without-canvas-painter builds UX without Qt Canvas Painter, a module of Qt that is GPLv3 or
bought: what that means for a program given to others is in doc/YourDeviceIn15Minutes.md.

The SDK checkout should be the revision this UX pins in .github/release-pair.json;
another one is said, not refused. The archive of a release has the revisions of its sources in
revisions.json beside them; its Install.bat asks where to and calls this (packaging/archive)."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time


UX = Path(__file__).absolute().parents[1]
# What the examples of a Qt window, and the training device, link.
SDK_COMPONENTS = ('device', 'qt_device_server', 'qt_connection')
# What Telemetry.Serial needs of the SDK, beside those.
SERIAL_SDK_COMPONENTS = ('qt_serial_transport',)
PIN = UX / '.github/release-pair.json'
# Beside the sources in the archive of a release, which are no git checkouts (tools/make_archive.py).
REVISIONS = UX.parent / 'revisions.json'
# Every file of an installation but itself: {"format": 1, "files": {"sdk/VERSION": "<SHA-256>"}}.
FILES = 'installed-files.json'


def pin_warning(sdk):
    """A sentence when the SDK checkout is not the revision this UX pins, else None."""
    try:
        pinned = json.loads(PIN.read_text(encoding='utf8'))['sdkRevision']
    except (OSError, ValueError, KeyError):
        return None
    try:
        # Never git there: unpacked inside somebody's repository it would name that one's revision.
        written = json.loads(REVISIONS.read_text(encoding='utf8'))['telemetry-sdk'] if sdk == UX.parent / 'telemetry-sdk' else None
    except (OSError, ValueError, KeyError):
        written = None
    try:
        found = written or subprocess.run(['git', '-C', str(sdk), 'rev-parse', 'HEAD'], stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL, encoding='utf8').stdout.strip()
    except OSError:
        found = ''
    if found == pinned:
        return None
    return ('Warning: this UX is released with the SDK at ' + pinned[:7] + ', and the checkout at ' + str(sdk)
            + (' is at ' + found[:7] if found else ' is not a git checkout whose revision can be read')
            + '. It is built as it is; if it fails to compile, run: git -C ' + str(sdk) + ' checkout ' + pinned[:7])


def plan(sdk, recording_and_serial, cobs_root, canvas_painter=True):
    """The CMake options of the SDK build and of the UX build."""
    components = SDK_COMPONENTS + (SERIAL_SDK_COMPONENTS if recording_and_serial else ())
    sdk_options = ['-DTELEMETRY_COMPONENTS=' + ';'.join(components)]
    ux_options = ['-DTELEMETRY_UX_BUILD_QT_CONNECTION=ON']
    if recording_and_serial:
        sdk_options.append('-DCOBS_ROOT=' + cobs_root.as_posix())
        ux_options += ['-DTELEMETRY_UX_BUILD_RECORDING=ON', '-DTELEMETRY_UX_BUILD_SERIAL=ON']
    if not canvas_painter:
        ux_options.append('-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF')
    return sdk_options, ux_options


def plain(path):
    """The whole path, without the .. it may have been typed with."""
    return Path(os.path.abspath(path))


def installed(sdk, qt, recording_and_serial, canvas_painter):
    """What installed.json says, beside the versions: the Qt kit, and which add-ons of it the packages need."""
    versions = {name: (source / 'VERSION').read_text(encoding='ascii').strip() for name, source in (('sdk', sdk), ('ux', UX))}
    return {'format': 1, **versions, 'qt': plain(qt).as_posix(), 'serial': recording_and_serial, 'recording': recording_and_serial,
            'canvasPainter': canvas_painter}


class NotBuilt(SystemExit):
    """title: which of the three."""

    def __init__(self, name, title, build):
        super().__init__('Not installed: ' + name + '; its build is left in ' + str(build))
        self.title = title


def seal(output, noted, files):
    """The last two files of an installation: the list of all that was put there, and installed.json, whose being there says
    that the rest is. files: their paths in output, without these two."""
    said = (json.dumps(noted, indent=2) + '\n').encode('utf8')
    sums = {path: hashlib.sha256((output / path).read_bytes()).hexdigest() for path in sorted(files)}
    sums['installed.json'] = hashlib.sha256(said).hexdigest()
    (output / FILES).write_text(json.dumps({'format': 1, 'files': sums}, indent=1) + '\n', encoding='utf8')
    (output / 'installed.json').write_bytes(said)


def say(line, end='\n'):
    print(line, end=end, flush=True)


def run(command, environment, log, title):
    """A step of a build; its exit code. log: a file for all that it says, while the console has only how far it is."""
    if log is None:
        return subprocess.run(command, env=environment).returncode
    log.write('\n> ' + subprocess.list2cmdline(command) + '\n')
    moves, said = sys.stdout.isatty(), -1
    with subprocess.Popen(command, env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding='utf8', errors='replace') as running:
        for line in running.stdout:
            log.write(line)
            step = re.match(r'\[(\d+)/(\d+)\]', line)
            percent = 100 * int(step[1]) // max(1, int(step[2])) if step else said
            if moves and percent > said:
                said = percent
                say(f'\r{title}: {percent} %', end='')
    log.flush()
    return running.returncode


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--qt', required=True, type=Path, help='the Qt 6.12 kit: the directory with its bin and lib')
    parser.add_argument('--output', required=True, type=Path, help='a new directory for sdk/ and ux/')
    parser.add_argument('--sdk-source', type=Path, default=UX.parent / 'telemetry-sdk',
                        help='the telemetry-sdk checkout (beside this one)')
    parser.add_argument('--recording-and-serial', action='store_true',
                        help='also build Telemetry.Recording and Telemetry.Serial (qml_recording, qml_serial); '
                             'needs --cobs-root. Takes longer')
    parser.add_argument('--cobs-root', type=Path, help='a checkout of https://github.com/shpegun60/cobs, for --recording-and-serial')
    parser.add_argument('--without-canvas-painter', action='store_true',
                        help='build UX without Qt Canvas Painter (GPLv3 or bought): the processor draws the plots')
    parser.add_argument('--log', type=Path, help='a file for all that cmake and the compiler say; the console then has only how far it is')
    args = parser.parse_args(argv)
    output, qt, sdk = plain(args.output), plain(args.qt), plain(args.sdk_source)
    if output.exists():
        parser.error('--output must not exist: nothing is overwritten')
    if not any((qt / lib / 'cmake/Qt6/Qt6Config.cmake').is_file() for lib in ('lib', 'lib64')):
        parser.error('--qt holds no lib/cmake/Qt6: it is a kit, as C:/Qt/6.12.0/mingw_64')
    if not (sdk / 'cmake/Modules.cmake').is_file():
        parser.error('No telemetry-sdk checkout at ' + str(sdk) + ': clone it there or give --sdk-source')
    cobs = plain(args.cobs_root) if args.cobs_root else None
    if args.recording_and_serial and not (cobs and (cobs / 'src/cobs/Cobs.h').is_file()):
        parser.error('--recording-and-serial needs --cobs-root: a checkout of https://github.com/shpegun60/cobs '
                     '(it holds src/cobs/Cobs.h)')
    warning = pin_warning(sdk)
    if warning:
        print(warning, flush=True)
    sdk_options, ux_options = plan(sdk, args.recording_and_serial, cobs, not args.without_canvas_painter)
    for tool in ('cmake', 'ninja'):
        if not shutil.which(tool):
            parser.error(tool + ' is not on PATH; with the Qt installer it is in <Qt>/Tools')
    environment = dict(os.environ)
    environment['PATH'] = str(qt / 'bin') + os.pathsep + environment.get('PATH', '')
    log = args.log.open('w', encoding='utf8') if args.log else None
    names = {'sdk': 'Telemetry SDK', 'ux': 'Telemetry UX', 'training-device': 'The training device'}
    files = set()
    for name, source, options, prefixes, place in (
            ('sdk', sdk, sdk_options, [qt], output / 'sdk'),
            ('ux', UX, ux_options, [output / 'sdk', qt], output / 'ux'),
            ('training-device', UX / 'examples/training_device', [], [output / 'sdk', qt], output)):
        began = time.monotonic()
        build = output / ('build-' + name)
        for command in (
                ['cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                 '-DCMAKE_PREFIX_PATH=' + ';'.join(path.as_posix() for path in prefixes),
                 '-DCMAKE_INSTALL_PREFIX=' + place.as_posix(), *options],
                ['cmake', '--build', build, '--target', 'install']):
            if run([str(part) for part in command], environment, log, names[name]):
                if log:
                    say('')
                raise NotBuilt(name, names[name], build)
        # CMake says itself what it has put there.
        files |= {Path(os.path.relpath(line, output)).as_posix() for line in (build / 'install_manifest.txt').read_text(encoding='utf8').splitlines() if line}
        shutil.rmtree(build)
        seconds = time.monotonic() - began
        say(('\r' if sys.stdout.isatty() else '') + f'{names[name]}: done in {seconds:.0f} s' if log
            else f'Installed {output / name} in {seconds:.0f} s')
    # Last: it is there only when all the rest is.
    seal(output, installed(sdk, qt, args.recording_and_serial, not args.without_canvas_painter), files)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
