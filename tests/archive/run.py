#!/usr/bin/env python3
"""The archive of a release (tools/make_archive.py) and what installs it (packaging/archive), without building
the libraries: that is a stand-in here, and tests/qt_device/page.py builds them once for real. MIT.

    python -B tests/archive/run.py --sdk ../telemetry-sdk --cobs ../cobs

What is in the archive and that it is the same each time; Install.bat or install.sh as a person starts them,
with no Python, an old one, no Qt, a Qt that lacks something, from another folder, out of a folder with a
space and other letters; and where the libraries go: refused folders, an installation of before that stays
whole, a build that fails, one that is stopped, a move that is stopped or refused at each file, two at once."""
import argparse
import calendar
import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import theirs
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names

ROOT = Path(__file__).resolve().parents[2]
WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
KIT = 'mingw_64' if WINDOWS else 'gcc_64'
done = 0


def expect(condition, what, said=''):
    global done
    if not condition:
        raise SystemExit(f'FAILED: {what}\n{said}')
    done += 1
    print('ok  ' + what, flush=True)


def load(file, name):
    spec = importlib.util.spec_from_file_location(name, file)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def put(path, text='x'):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf8')
    return path


def tree(folder):
    return {path.relative_to(folder).as_posix(): path.read_bytes() for path in sorted(folder.rglob('*')) if path.is_file()}


def make_qt(root, version='6.12.0', without=()):
    """A Qt as its installer leaves it, as far as it is looked at."""
    kit = root / version / KIT
    put(kit / 'lib/cmake/Qt6/Qt6Config.cmake')
    put(kit / 'lib/cmake/Qt6/Qt6ConfigVersionImpl.cmake', f'set(PACKAGE_VERSION "{version}")\n')
    put(kit / 'mkspecs/qconfig.pri', 'QT_GCC_MAJOR_VERSION = 15\n')
    for module in ('Qt6SerialPort', 'Qt6CanvasPainter'):
        if module not in without:
            put(kit / 'lib/cmake' / module / (module + 'Config.cmake'))
    for name, place in (('cmake', 'CMake_64/bin'), ('ninja', 'Ninja'), ('g++', 'mingw1510_64/bin')):
        if name not in without:
            put(root / 'Tools' / place / (name + EXE))
    return kit


def archive_checks(args, work):
    """What is in it, and that nothing but the commits decides."""
    make = load(ROOT / 'tools/make_archive.py', 'make_archive')
    options = ['--sdk', str(args.sdk), '--cobs', str(args.cobs)] + (['--sdk-revision', args.sdk_revision] if args.sdk_revision else [])
    file = make.main([*options, '--output', str(work / 'one')])
    # Another checkout of the same commit, with other line ends, a changed file and one more.
    clone = work / 'clone'
    subprocess.run(['git', 'clone', '--quiet', '-c', 'core.autocrlf=true', ROOT.as_posix(), str(clone)], check=True)
    put(clone / 'README.md', 'changed')
    put(clone / 'not of git.txt')
    put(clone / 'tools/make_archive.py', (ROOT / 'tools/make_archive.py').read_text(encoding='utf8'))
    here = lambda path: str(Path(path).resolve())
    again = subprocess.run([sys.executable, '-B', str(clone / 'tools/make_archive.py'), '--sdk', here(args.sdk), '--cobs', here(args.cobs), *options[4:],
                            '--output', str(work / 'two')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf8')
    expect(again.returncode == 0, 'an archive from another checkout', again.stdout)
    expect('not committed' in again.stdout, 'what is not committed is said')
    expect(file.read_bytes() == (work / 'two' / file.name).read_bytes(), 'the same commits give the same bytes')
    expect(file.stat().st_size < 12e6, f'a few megabytes: {file.stat().st_size / 1e6:.1f}')

    with zipfile.ZipFile(file) as packed:
        names = packed.namelist()
        packed.extractall(work / 'unpacked')
        runs = packed.getinfo(file.stem + '/install.sh').external_attr >> 16
        days = {entry.date_time for entry in packed.infolist()}
    committed = int(subprocess.run(['git', '-C', str(ROOT), 'show', '-s', '--format=%ct', 'HEAD'], stdout=subprocess.PIPE, check=True).stdout)
    expect(len(days) == 1 and calendar.timegm((*days.pop(), 0, 0, 0)) < committed - 24 * 3600, 'its files have one day, and it is past wherever they are unpacked')
    folder = work / 'unpacked' / file.stem
    expect({path.name for path in folder.iterdir()} == {'Install.bat', 'install.sh', 'README.txt', 'revisions.json', 'telemetry-sdk', 'telemetry-ux', 'cobs'},
           'on top: what is started, what is read, and the three sources')
    expect(not [name for name in names if '/.git/' in name or 'not of git' in name] and all(name.startswith(file.stem + '/') for name in names),
           'one folder, nothing of git itself and nothing untracked')
    expect(runs == 0o100755 and b'\r' not in (folder / 'install.sh').read_bytes(), 'install.sh can be started and has the line ends of Linux')
    lines = (folder / 'Install.bat').read_bytes()
    expect(lines.count(b'\r\n') == lines.count(b'\n') and lines.isascii(), 'Install.bat has the line ends cmd.exe wants')
    version = (ROOT / 'VERSION').read_text(encoding='ascii').strip()
    readme = (folder / 'README.txt').read_text(encoding='ascii')
    expect(f'v{version}/doc' in readme and '@' not in readme and len(readme.splitlines()) < 50, 'README.txt names the version and is a screen long')
    pinned = json.loads((folder / 'telemetry-ux/.github/release-pair.json').read_text(encoding='utf8'))
    noted = json.loads((folder / 'revisions.json').read_text(encoding='utf8'))
    expect(noted['telemetry-sdk'] == (args.sdk_revision and noted['telemetry-sdk'] or pinned['sdkRevision']) and noted['cobs'] == pinned['cobsRevision']
           and noted['version'] == version, 'the revisions are the pinned ones')
    packages = load(folder / 'telemetry-ux/tools/install_packages.py', 'packed_install_packages')
    expect(packages.pin_warning(folder / 'telemetry-sdk') is None or args.sdk_revision, 'install_packages.py knows them without git')
    expect({path.suffix for path in (folder / 'cobs/src').rglob('*') if path.is_file()} <= {'.h', '.hpp', '.cpp'}
           and all((folder / 'cobs' / name).is_file() for name in ('LICENSE', 'src/cobs/Cobs.h', 'src/cobs/Encoder.cpp', 'src/cobs/Decoder.cpp')),
           'of COBS what is built, and its licence')
    return folder


def started_checks(folder, work):
    """Install.bat or install.sh, as a person starts them. Nothing is built: --look, or it ends before."""
    # Out of a folder with a space and other letters; the sources are read there, so all of them are there.
    place = work / ('Мої файли & інше' if WINDOWS else 'Мої файли')
    place.parent.mkdir(exist_ok=True)
    shutil.copytree(folder, place / folder.name)
    folder = place / folder.name
    nothing, elsewhere = work / 'nothing', work / 'elsewhere'
    nothing.mkdir()
    elsewhere.mkdir()
    qt = make_qt(work / 'Qt here')
    system = str(Path(os.environ['SystemRoot']) / 'System32') if WINDOWS else ''

    def start(*arguments, path=(), cwd=elsewhere, home=nothing, answer='', **more):
        environment = {name: value for name, value in os.environ.items() if name.upper() not in ('CMAKE_PREFIX_PATH', 'PATH')}
        environment.update(LOCALAPPDATA=str(home), ProgramFiles=str(home), HOME=str(home), USERPROFILE=str(home), XDG_CONFIG_HOME=str(home / 'settings'),
                           PATH=os.pathsep.join([*map(str, path), *([system] if system else [])]), PYTHONIOENCODING='utf8', **more)
        if WINDOWS:
            # As a person writes them: in quotes, but for a plain word.
            command = ' '.join(each if re.fullmatch(r'[\w-]+', each) else f'"{each}"' for each in (str(folder / 'Install.bat'), *arguments))
            command = f'"{Path(system) / "cmd.exe"}" /d /c "{command}"'
        else:
            command = ['/bin/sh', str(folder / 'install.sh'), *arguments]
        result = subprocess.run(command, cwd=cwd, env=environment, input=answer.encode('utf8'), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        return result.returncode, ' '.join(result.stdout.decode('utf8', 'replace').split())

    # A Python in a folder of its own: this one, or one that says it is old.
    real, old = work / 'python real', work / 'python old'
    if WINDOWS:
        put(real / 'python.bat', f'@"{sys.executable}" %*\n')
        put(old / 'python.bat', '@exit /b 3108\n')
    else:
        for file, text in ((real / 'python3', f'#!/bin/sh\nexec "{sys.executable}" "$@"\n'), (old / 'python3', '#!/bin/sh\nexit 1\n')):
            put(file, text).chmod(0o755)
    tools = [] if WINDOWS else [work / 'sh tools']
    if not WINDOWS:
        tools[0].mkdir()
        for name in ('dirname',):
            (tools[0] / name).symlink_to(shutil.which(name))

    code, said = start('--look', path=tools)
    expect(code == 1 and 'Python: not found. 3.10 or newer is enough.' in said, 'without Python it says so and installs nothing', said)
    code, said = start('--look', path=[old, *tools])
    expect(code == 1 and ('only 3.8 is here; it takes 3.10 or newer. 3.8 stays.' if WINDOWS else 'Python: not found') in said, 'an old Python', said)
    code, said = start('--look', '--qt', str(qt), path=[old, real, *tools] if not WINDOWS else [real, *tools])
    if WINDOWS:
        expect(code == 0 and 'This computer has all that is needed.' in said and 'Qt 6.12.0, in ' + str(work / 'Qt here') in said, 'all is here, started from another folder', said)
    code, said = start('--look', '--qt', str(nothing), path=[real, *tools])
    expect(code == 1 and 'There is no Qt in' in said, 'a folder without a Qt', said)
    broken = make_qt(work / 'Qt broken', without=('Qt6CanvasPainter', 'ninja'))
    code, said = start('--look', '--qt', str(broken), path=[real, *tools])
    if WINDOWS:
        expect(code == 1 and 'Qt 6.12.0 is here without Qt Canvas Painter and Ninja. Add it in the Qt installer.' in said and 'needs 1 more thing' in said
               and 'Nothing is installed yet' in said, 'a Qt that is not whole', said)
    code, said = start('--to', 'Telemetry', '--qt', str(qt), path=[real, *tools])
    expect(code == 1 and 'Its path begins with' in said, 'a folder that is none, by an argument', said)
    # As after a double click: it finds the Qt by itself, asks, and the window stays until a key.
    home = work / 'home with Qt'
    make_qt(home / 'Qt')
    if not WINDOWS:
        put(tools[0] / 'g++')
    code, said = start(path=[real, *tools], home=home, answer='Telemetry\n', SystemDrive=str(home))
    expect(code == 1 and 'Qt 6.12.0, in ' + str(home / 'Qt') in said and 'Where shall the libraries be?' in said and 'Press Enter for ' + str(home / 'Telemetry') in said
           and said.index('Its path begins with') < said.index('Nothing was installed.') and ('Press a key to close this window.' in said) == WINDOWS, 'a double click asks one thing', said)
    expect(not any(elsewhere.iterdir()) and not list(nothing.rglob('libraries.json')) and not (home / 'Telemetry').exists(), 'nothing was made for all that')

    # The folder that is offered, on this computer's own drive: there an ordinary user may make folders and no files. --look writes nothing.
    if WINDOWS:
        import ctypes
        if ctypes.windll.shell32.IsUserAnAdmin():
            print('skipped: C:\\Telemetry as an ordinary user, for this runs with the rights of an administrator', flush=True)
        else:
            drive = os.environ['SystemDrive'] + '\\'
            for name in ('Telemetry', 'Telemetry of a check'):
                if not os.path.exists(drive + name):
                    code, said = start('--look', '--to', drive + name, '--qt', str(qt), path=[real])
                    expect(code == 0 and 'all that is needed' in said and not os.path.exists(drive + name), f'an ordinary user may have the libraries in {drive}{name}', said)

        # What cmd.exe reads twice arrives whole: the folder of the archive, and what is said after the name.
        strange = work / '100% a^b & 50%done% (x86)!'
        put(strange / 'telemetry-ux/packaging/archive/install.py', 'import json, sys\nprint("GOT", json.dumps(sys.argv[1:]))\n')
        put(strange / 'telemetry-sdk/CreateClientCode.bat', '@echo SETUP %1\n')
        shutil.copy(folder / 'Install.bat', strange)
        kept, folder = folder, strange
        code, said = start(answer='\n\n')
        expect('SETUP --python-only' in said and 'cannot find' not in said, 'the setup of Python is started out of any folder', said)
        for named in ('C:\\a^b', 'C:\\a^b c', 'C:\\100%x', 'C:\\50%done%', 'C:\\R&D (x) y!', 'C:\\Telemetry'):
            code, said = start('--to', named, '--look', path=[real])
            expect('GOT ' + json.dumps(['--to', named, '--look']) in said, f'said and arrived: {named}', said)
        code, said = start(path=[real], answer='\n')
        expect('GOT []' in said, 'and nothing where nothing is said', said)
        # A Python that is found in the folder of a person called so.
        home = work / 'a^b 100% (x)'
        python = home / 'Programs/Python/Python313'
        subprocess.run([sys.executable, '-m', 'venv', '--without-pip', str(python)], check=True)
        shutil.copy(python / 'Scripts/python.exe', python)
        code, said = start('--look', home=home)
        expect('GOT ["--look"]' in said, 'a Python in a folder with such a name', said)
        folder = kept

    # The first file alone, as from inside the zip.
    alone = work / 'alone'
    alone.mkdir()
    name = 'Install.bat' if WINDOWS else 'install.sh'
    shutil.copy(folder / name, alone)
    kept, folder = folder, alone
    code, said = start('--look', path=[real, *tools])
    folder = kept
    expect(code == 1 and 'Unpack the whole zip file into a folder first' in said, 'started inside the zip', said)
    return folder


class Desk:
    """install.py of an archive in this process, on a computer that is made up, with a stand-in for the build."""

    def __init__(self, folder, work):
        self.work = work
        work.mkdir(parents=True)
        self.tool = load(folder / 'telemetry-ux/packaging/archive/install.py', 'install_' + work.name)
        self.tool.NEEDS_BYTES = 0
        self.root = work / 'drive'
        self.root.mkdir()
        self.qt = make_qt(self.root / 'Qt')
        self.home = work / 'home'
        self.tool.qt_roots = lambda: [self.root / 'Qt']
        self.tool.path_folders = lambda: [self.root / 'Qt/Tools' / each for each in ('CMake_64/bin', 'Ninja', 'mingw1510_64/bin')]
        self.offer(self.root / 'Telemetry')
        self.tool.SLACK = 0.2
        self.tool.settings = lambda: self.home / 'Telemetry'
        self.target = self.root / 'Telemetry'
        self.builds, self.during, self.stamp = [], None, 'first'
        self.more = lambda output: []  # puts more files there, and says which

    def offer(self, folder):
        """The folder that is offered to somebody who has none yet."""
        self.tool.usual = lambda: folder

    def build(self, options):
        """What install_packages.py leaves, and a look at the world in the middle of it."""
        given, self.last = dict(zip(options, options[1:])), options
        output = Path(given['--output'])
        assert not output.exists(), 'it refuses a folder that is there'
        self.builds.append({**given, 'PATH': os.environ['PATH'], 'TMP': os.environ.get('TMP'), 'CXX': os.environ.get('CXX')})
        put(output / 'sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', self.stamp)
        if self.during:
            self.during(output)
        put(output / 'ux/lib/cmake/TelemetryUX/TelemetryUXConfig.cmake', self.stamp)
        put(output / self.tool.ITEMS[2], self.stamp)
        version = (self.tool.UX / 'VERSION').read_text(encoding='ascii').strip()
        self.tool.install_packages.seal(output, {'format': 1, 'sdk': '1.4.0', 'ux': version, 'qt': given['--qt'], 'serial': True},
                                        ['sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', 'ux/lib/cmake/TelemetryUX/TelemetryUXConfig.cmake', self.tool.ITEMS[2],
                                         *self.more(output)])
        return 0

    def run(self, *arguments, answers=None):
        """(its code, what it said); with answers it asks, as after a double click."""
        said, typed = io.StringIO(), iter(answers or [])

        def answer(prompt):
            said.write(prompt)
            try:
                return next(typed)
            except StopIteration:
                raise EOFError from None
        self.tool.input = answer
        # One module for every desk of this process.
        self.tool.install_packages.main = self.build
        with contextlib.redirect_stdout(said):
            code = self.tool.main([] if answers is not None else ['--to', str(self.target), *arguments])
        return code, ' '.join(said.getvalue().split())

    def whole(self, stamp):
        """All of one build is in its place, and nothing else."""
        found = tree(self.target)
        return set(found) == {'sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', 'ux/lib/cmake/TelemetryUX/TelemetryUXConfig.cmake', *self.tool.ITEMS[2:]} \
            and all(text == stamp.encode() for name, text in found.items() if not name.endswith('.json'))


def folder_checks(archive, work):
    # --- The first time, asked: a few folders that cannot be, then the one offered.
    desk = Desk(archive, work / 'a')
    put(desk.root / 'Projects/mine.txt')
    put(desk.root / 'a file')
    closed = desk.root / 'closed'
    closed.mkdir()
    # Everybody, so that it holds for an administrator too.
    lock = lambda on: subprocess.run(['icacls', str(closed), *(['/deny', '*S-1-1-0:(AD,WD)'] if on else ['/remove:d', '*S-1-1-0'])], stdout=subprocess.DEVNULL,
                                     check=True) if WINDOWS else closed.chmod(0o555 if on else 0o755)
    lock(True)
    refused = [('Telemetry', 'Its path begins with'), (str(desk.root / 'Projects'), 'has other files in it, mine.txt for one. They stay as they are.'),
               (str(desk.root / 'a file'), 'is a file'), (str(closed / 'x'), 'You may not create files in')]
    if WINDOWS:
        refused += [('C:\\Бібліотеки', 'Qt does not find a folder called Бібліотеки. Its own tool takes only plain Latin letters. A space is fine.'),
                    ('\\\\server\\share', 'network path'), ('C:\\', 'Choose a folder on it, C:\\Telemetry for one'), ('Q:\\Telemetry', 'There is no drive Q:'),
                    ('C:\\' + 'long' * 30, 'too long'), ('C:\\con\\x', 'cannot be taken')]
    before = dict(os.environ)
    code, said = desk.run(answers=[each for each, _ in refused] + [''])
    lock(False)
    for typed, words in refused:
        expect(words in said, f'refused: {typed[-40:]}', said)
    expect(code == 0 and desk.whole('first') and len(desk.builds) == 1, 'then the folder that is offered, by Enter alone', said)
    expect(dict(os.environ) == before, 'no variable of the environment is another afterwards')
    noted = json.loads((desk.home / 'Telemetry/libraries.json').read_text(encoding='utf8'))
    expect(noted == {'format': 1, 'libraries': desk.target.as_posix()}, 'where they are is noted for the client')
    built = desk.builds[0]
    expect(built['PATH'].startswith(str(desk.qt / 'bin') + os.pathsep) and built['CXX'] is None and '--log' in built
           and Path(built['--output']).parent.parent == desk.target, 'built beside, with this Qt first, its words in a log')
    installed = json.loads((desk.target / 'installed.json').read_text(encoding='utf8'))
    expect(installed['serial'] and len(installed['uxRevision']) == 40 and len(installed['sdkRevision']) == 40, 'installed.json says of which commits they are')
    for words in ('Your own Qt program', 'step 2 of https://', 'training-device', str(desk.target)):
        expect(words in said, 'at the end it says: ' + words, said)

    # --- Once more: nothing is built, and nothing changes.
    before = tree(desk.target)
    code, said = desk.run(answers=[''])
    expect(code == 0 and 'already, whole. Nothing is built again.' in said and len(desk.builds) == 1 and tree(desk.target) == before, 'started once more, it builds nothing', said)
    code, said = desk.run('--again')
    expect(code == 0 and len(desk.builds) == 2 and desk.whole('first'), 'but when it is asked for')

    # --- An older one stays whole while the new one is built, and other files of the folder for good.
    packed = [name for name in tree(desk.target) if name not in desk.tool.ITEMS[3:]]
    desk.tool.install_packages.seal(desk.target, {'format': 1, 'sdk': '1.4.0', 'ux': '1.8.0', 'qt': desk.qt.as_posix()}, packed)
    old = tree(desk.target)
    seen = []
    desk.during = lambda output: seen.append({name: data for name, data in tree(desk.target).items() if not name.startswith('.new/')})
    desk.stamp = 'second'
    put(desk.target / 'my notes.txt', 'mine')
    code, said = desk.run()
    expect(code == 0 and 'Telemetry UX 1.8.0 is in' in said and 'It stays until the new one is built.' in said, 'an older one is said', said)
    expect(seen == [{**old, 'my notes.txt': b'mine'}], 'and is whole while the new one is built')
    expect((desk.target / 'my notes.txt').read_text() == 'mine', 'what somebody put beside it stays')
    (desk.target / 'my notes.txt').unlink()
    expect(desk.whole('second'), 'then the new one is there, and nothing of the build')

    # --- The build fails, and is stopped: the one before is as it was.
    def fails(output):
        raise desk.tool.install_packages.NotBuilt('ux', 'Telemetry UX', output / 'build-ux')

    def stopped(output):
        raise KeyboardInterrupt
    for why, words, left in ((fails, 'Telemetry UX could not be built. What was there before is as it was. All that the compiler said is in', False), (stopped, 'Stopped. What was there before is as it was.', True)):
        desk.during, desk.stamp = why, 'third'
        code, said = desk.run('--again')
        expect(code == 1 and words in said, words, said)
        expect((desk.target / '.new').exists() == left, 'what is left of a build that ' + ('was stopped' if left else 'failed'))
        expect('its build is left' not in said and '.new' not in said, 'and it names no folder that is not there', said)
        expect({name: data for name, data in tree(desk.target).items() if not name.startswith('.new/')}['sdk/lib/cmake/Telemetry/TelemetryConfig.cmake'] == b'second',
               'and what was there before is there')
    desk.during = None
    code, said = desk.run('--again')
    expect(code == 0 and desk.whole('third'), 'the next start begins anew over what a stopped one left')

    # --- The move into its place: refused at each file, all goes back; cut off at each, the next start ends it.
    move = desk.tool.create_project.move
    count = 2 * len(desk.tool.ITEMS)
    for at in range(count):
        for cut in (False, True):
            desk.stamp, calls, before = f'move {at} {cut}', [], tree(desk.target)

            def moved(source, target):
                calls.append(source)
                if len(calls) == at + 1:
                    raise KeyboardInterrupt if cut else PermissionError(13, 'It is in use', str(source))
                move(source, target)
            desk.tool.create_project.move = moved
            code, said = desk.run('--again')
            desk.tool.create_project.move = move
            assert code == 1, said
            if not cut:
                now = {name: data for name, data in tree(desk.target).items() if not name.startswith('.new/')}
                assert now == before and 'is in use, so nothing was changed' in said, said
            builds = len(desk.builds)
            code, said = desk.run()
            assert code == 0 and desk.whole(desk.stamp) and len(desk.builds) == builds, f'{at} {cut}: {said}'
    expect(True, f'a move that is refused or cut off at each of its {count} steps: all or none, and the next start ends it without a new build')

    # Cut off between the two, the build is not lost either.
    def cut(target):
        raise KeyboardInterrupt
    swap, desk.tool.swap, desk.stamp = desk.tool.swap, cut, 'between'
    code, said = desk.run('--again')
    desk.tool.swap, builds = swap, len(desk.builds)
    expect(code == 1 and 'Stopped. What was there before is as it was.' in said, 'stopped when all is built', said)
    code, said = desk.run()
    expect(code == 0 and desk.whole('between') and len(desk.builds) == builds, 'the next start only puts it in its place', said)

    # Cut off half way, and then started from the archive of another version, whose build fails: what is there is whole.
    desk.stamp, calls = 'half', []

    def third(source, target):
        calls.append(source)
        if len(calls) == 3:
            raise KeyboardInterrupt
        move(source, target)
    desk.tool.create_project.move = third
    code, said = desk.run('--again')
    desk.tool.create_project.move, wanted = move, desk.tool.wanted
    expect(code == 1 and 'Start this file again: it ends that.' in said, 'stopped half way into its place', said)
    desk.tool.wanted, desk.during = (lambda *of: {**wanted(*of), 'uxRevision': 'another'}), fails
    code, said = desk.run()
    desk.tool.wanted, desk.during = wanted, None
    expect(code == 1 and 'Telemetry UX could not be built' in said and desk.whole('half'), 'another version begins with a whole one', said)

    # --- No room for the build: said before anything is made.
    before, desk.tool.NEEDS_BYTES = tree(desk.target), 1 << 60
    code, said = desk.run('--again')
    desk.tool.NEEDS_BYTES = 0
    expect(code == 1 and 'MB free. The build needs' in said and tree(desk.target) == before, 'a disk without room', said)

    # --- Two at once: the second says so and touches nothing.
    second = []
    other = Desk(archive, work / 'b')
    other.tool.settings, other.target = desk.tool.settings, desk.target
    desk.during, desk.stamp = (lambda output: second.append(other.run('--again'))), 'last'
    code, _ = desk.run('--again')
    expect(code == 0 and desk.whole('last') and second[0][0] == 1 and 'runs already, in another window' in second[0][1] and not other.builds, 'two at once', str(second))

    # --- Qt: the one the libraries stand on, else the newest that is whole; gone, another; none.
    desk = Desk(archive, work / 'c')
    make_qt(desk.root / 'Qt', '6.12.3')
    make_qt(desk.root / 'Qt', '6.10.1')
    make_qt(desk.root / 'Qt', '6.13.0', without=('Qt6SerialPort',))
    desk.run()
    expect(desk.builds[-1]['--qt'] == str(desk.root / 'Qt/6.12.3' / KIT), 'the newest Qt that is whole', str(desk.builds))
    make_qt(desk.root / 'Qt', '6.12.4')
    desk.run('--again')
    expect(desk.builds[-1]['--qt'] == str(desk.root / 'Qt/6.12.3' / KIT), 'the Qt that the libraries there stand on goes before a newer one')
    shutil.rmtree(desk.root / 'Qt/6.12.3')
    code, said = desk.run()
    expect(code == 0 and desk.builds[-1]['--qt'] == str(desk.root / 'Qt/6.12.4' / KIT), 'and is built again for another when it is gone', said)
    for version in ('6.12.0', '6.12.4', '6.13.0'):
        shutil.rmtree(desk.root / 'Qt' / version)
    code, said = desk.run()
    expect(code == 1 and 'only 6.10.1 is here.' in said and '6.10.1 stays' in said, 'only an older Qt', said)
    shutil.rmtree(desk.root / 'Qt')
    code, said = desk.run()
    expect(code == 1 and 'Qt 6.12: not found. In the Qt installer choose Qt 6.12' in said and 'https://www.qt.io' in said and 'needs 1 more thing' in said, 'no Qt', said)

    # --- Named from where one stands, a Qt is noted as it is: the note is read from another folder.
    desk, back = Desk(archive, work / 'g'), os.getcwd()
    os.chdir(desk.root)
    try:
        code, said = desk.run('--qt', os.path.join('Qt', '6.12.0', KIT))
    finally:
        os.chdir(back)
    noted = json.loads((desk.target / 'installed.json').read_text(encoding='utf8'))['qt']
    expect(code == 0 and noted == desk.qt.as_posix() and desk.builds[0]['--qt'] == str(desk.qt), 'a Qt named from where one stands: ' + noted, said)

    # --- What was chosen before is kept when it is started again as by a double click: the folder, the Qt, without Qt Canvas Painter.
    desk = Desk(archive, work / 'h')
    desk.target = desk.root / 'Mine/Libraries'
    code, said = desk.run('--without-canvas-painter')
    expect(code == 0 and len(desk.builds) == 1, 'into a folder of one\'s own, without Qt Canvas Painter', said)
    make_qt(desk.root / 'Qt', '6.12.5')
    before = tree(desk.root), (desk.home / 'Telemetry/libraries.json').read_bytes()
    for answer, how in (('', 'Enter'), (str(desk.target), 'the folder typed')):
        code, said = desk.run(answers=[answer])
        expect(code == 0 and f'Press Enter for {desk.target},' in said and 'already, whole. Nothing is built again.' in said and len(desk.builds) == 1
               and (tree(desk.root), (desk.home / 'Telemetry/libraries.json').read_bytes()) == before, f'started again, {how}: the same folder, Qt and choice', said)
    code, said = desk.run()
    expect(code == 0 and len(desk.builds) == 1, 'and with --to as well', said)

    def older():
        """The same, of an earlier commit."""
        files, noted = desk.tool.list_of(desk.target), json.loads((desk.target / 'installed.json').read_text(encoding='utf8'))
        desk.tool.install_packages.seal(desk.target, {**noted, 'uxRevision': 'older'}, [name for name in files if name != 'installed.json'])

    def before_the_build(words, said):
        return words in said and said.index(words) < said.index('are built from their sources now')
    older()
    code, said = desk.run(answers=[''])
    expect(code == 0 and '--without-canvas-painter' in desk.last and desk.builds[-1]['--qt'] == str(desk.qt)
           and before_the_build('They stay without Qt Canvas Painter, as they were. --with-canvas-painter changes that.', said), 'a new version stays without it, and says so', said)
    code, said = desk.run('--with-canvas-painter')
    expect(code == 0 and '--without-canvas-painter' not in desk.last and before_the_build('They are built with Qt Canvas Painter now, as you said; they were without it.', said),
           'with it when it is asked for, said before the build', said)
    code, said = desk.run('--without-canvas-painter')
    expect(code == 0 and '--without-canvas-painter' in desk.last and before_the_build('They are built without Qt Canvas Painter now, as you said', said), 'and without it again', said)
    # A Qt without that part is good for these libraries, and for no others.
    shutil.rmtree(desk.qt)
    shutil.rmtree(desk.root / 'Qt/6.12.5/' / KIT / 'lib/cmake/Qt6CanvasPainter')
    code, said = desk.run(answers=[''])
    expect(code == 0 and desk.builds[-1]['--qt'] == str(desk.root / 'Qt/6.12.5' / KIT) and before_the_build('which is not there any more. Now it is the one in', said),
           'the Qt is gone: another one, said before the build', said)
    shutil.rmtree(desk.target)
    code, said = desk.run(answers=[''])
    expect(code == 1 and 'without Qt Canvas Painter' in said and 'Where shall the libraries be?' not in said, 'the libraries are gone: nothing of them is kept', said)
    make_qt(desk.root / 'Qt', '6.12.6')
    code, said = desk.run(answers=[''])
    expect(code == 0 and f'Press Enter for {desk.root / "Telemetry"},' in said and (desk.root / 'Telemetry/installed.json').is_file(), 'and the usual folder is offered again', said)
    # Typed, a folder whose libraries stand on a Qt that is not among the others.
    far = make_qt(desk.root / 'Far')
    desk.target = desk.root / 'Third'
    desk.run('--qt', str(far))
    (desk.home / 'Telemetry/libraries.json').unlink()
    builds, (code, said) = len(desk.builds), desk.run(answers=[str(desk.target)])
    expect(code == 0 and len(desk.builds) == builds and f'Qt 6.12.0, in {desk.root / "Far"}' in said, 'the Qt is chosen when the folder is known', said)

    # --- Ordinary use leaves files between ours. The page's own commands run the SDK's Python from where it is installed.
    desk = Desk(archive, work / 'use')
    tools = 'sdk/share/telemetry/tools/telemetry_codegen'

    def with_tools(output):
        shutil.copytree(archive / 'telemetry-sdk/tools/telemetry_codegen', output / tools)
        return [path.relative_to(output).as_posix() for path in (output / tools).rglob('*') if path.is_file()]
    desk.more = with_tools
    desk.run()

    def used():
        environment = {name: value for name, value in os.environ.items() if name != 'PYTHONDONTWRITEBYTECODE'}
        for level in ((), ('-O',)):
            subprocess.run([sys.executable, *level, str(desk.target / tools), 'inspect', str(archive / 'telemetry-ux/examples/training_device/descriptor.bin'), '--table'],
                           env=environment, stdout=subprocess.DEVNULL, check=True)
        if WINDOWS:
            for name in ('desktop.ini', 'Thumbs.db'):
                for folder in (desk.target, desk.target / 'sdk'):
                    if not (folder / name).exists():
                        subprocess.run(['attrib', '+h', '+s', str(put(folder / name, '[.ShellClassInfo]'))], check=True)
        (desk.target / 'sdk/share/telemetry/tools/__pycache__').mkdir(exist_ok=True)
        return list(desk.target.rglob('*.pyc'))
    left = used()
    expect(len(left) > 10 and any('.opt-1.' in path.name for path in left), f'the SDK\'s tool leaves {len(left)} files of Python\'s where it is installed')
    code, said = desk.run()
    expect(code == 0 and 'already, whole. Nothing is built again.' in said and len(desk.builds) == 1, 'started again after that, it builds nothing', said)
    older()
    code, said = desk.run()
    expect(code == 0 and len(desk.builds) == 2 and not list(desk.target.rglob('*.pyc')) and not (desk.target / '.new').exists(), 'a new version replaces it', said)
    used()
    code, said = desk.run('--again')
    expect(code == 0 and len(desk.builds) == 3 and not list(desk.target.rglob('*.pyc')), 'and so does --again', said)

    # --- An old file is held when it has to go: the next start ends that, as it is said.
    held, unlink = [], os.unlink

    def refuses(path, *more, **named):
        if not held and '.new' in str(path) and Path(path).name == 'TelemetryUXConfig.cmake':
            held.append(path)
            raise PermissionError(13, 'It is in use', str(path))
        return unlink(path, *more, **named)
    os.unlink, desk.stamp = refuses, 'held'
    try:
        code, said = desk.run('--again')
    finally:
        os.unlink = unlink
    expect(code == 0 and held and 'is in use and could not be deleted. The next start does it' in said, 'an old file that is held is said', said)
    builds, (code, said) = len(desk.builds), desk.run()
    expect(code == 0 and not (desk.target / '.new').exists() and len(desk.builds) == builds, 'and the next start does it', said)

    # --- A zip knows no time zone: unpacked in America on the day of the release, its files are hours ahead.
    desk = Desk(archive, work / 'time')

    def ahead(output, end=None):
        for path in output.rglob('*'):
            os.utime(path, (time.time() + 6 * 3600,) * 2)
        if end:
            raise end
    for end, words in ((KeyboardInterrupt(), 'Stopped.'), (desk.tool.install_packages.NotBuilt('ux', 'Telemetry UX', 'x'), 'Telemetry UX could not be built.'), (None, 'What is next')):
        desk.during = lambda output: ahead(output, end)
        code, said = desk.run()
        expect(words in said, 'files with a time to come: ' + words, said)
    expect(code == 0 and desk.whole('first'), 'and it ends well', said)

    # --- A first installation in a folder of one's own, cut off or refused while it is put there, is ended by Enter.
    for at, (cut, words) in enumerate(((KeyboardInterrupt(), 'Start this file again: it ends that.'), (PermissionError(13, 'It is in use', 'x'), 'start this file again: the new'))):
        desk = Desk(archive, work / f'enter{at}')
        desk.target, calls, move = desk.root / 'Mine', [], desk.tool.create_project.move

        def fourth(source, target):
            calls.append(source)
            if len(calls) == 3:
                raise cut
            move(source, target)
        desk.tool.create_project.move = fourth
        code, said = desk.run(answers=[str(desk.target)])
        desk.tool.create_project.move = move
        expect(code == 1 and words in said, 'a first one, not put in its place: ' + words, said)
        code, said = desk.run(answers=[''])
        expect(code == 0 and f'Press Enter for {desk.target},' in said and desk.whole('first') and len(desk.builds) == 1 and not (desk.root / 'Telemetry').exists(),
               'by Enter alone it is ended', said)
    # Stopped before that, in the build: nothing of it is offered, so its folder is named.
    desk = Desk(archive, work / 'enter2')
    desk.target, desk.during = desk.root / 'Mine', stopped
    code, said = desk.run(answers=[str(desk.target)])
    expect(code == 1 and f'Start this file again and type {desk.target} to begin anew.' in said, 'a first one, stopped in the build: its folder is named', said)
    desk.target, desk.during = desk.root / 'Telemetry', stopped
    code, said = desk.run(answers=[''])
    expect(code == 1 and 'Start this file again to begin anew.' in said, 'and not where Enter is enough', said)

    # --- Where folders may be made and no files, as on C:\: the new folder is one.
    if WINDOWS:
        desk = Desk(archive, work / 'rights')
        shut = desk.root / 'shut'
        shut.mkdir()
        rights = lambda *what: subprocess.run(['icacls', str(shut), *what], stdout=subprocess.DEVNULL, check=True)
        desk.target = shut / 'Telemetry'
        desk.offer(desk.target)
        for right, may in (('WD', True), ('AD', False)):
            rights('/deny', f'*S-1-1-0:({right})')
            try:
                code, said = desk.run(answers=[''])
            finally:
                rights('/remove:d', '*S-1-1-0')
            expect(code == (0 if may else 1) and desk.target.exists() == may and ('You may not create files in' in said) != may,
                   'a new folder where ' + ('files may not be made, but folders' if may else 'folders may not be made'), said)
            shutil.rmtree(desk.target, ignore_errors=True)
        # One that is there gets files.
        desk.target.mkdir()
        subprocess.run(['icacls', str(desk.target), '/deny', '*S-1-1-0:(WD)'], stdout=subprocess.DEVNULL, check=True)
        code, said = desk.run()
        subprocess.run(['icacls', str(desk.target), '/remove:d', '*S-1-1-0'], stdout=subprocess.DEVNULL, check=True)
        expect(code == 1 and 'You may not create files in' in said, 'but one that is there, where files may not be made, is refused', said)

    @contextlib.contextmanager
    def once(name, wrong, when):
        """os.<name> or Path.<name> goes wrong the first time that when(path) is so."""
        owner = Path if name == 'write_text' else os
        real, done = getattr(owner, name), []

        def call(path, *more, **named):
            if not done and when(Path(path)):
                done.append(path)
                if name == 'write_text':
                    real(path, more[0][:len(more[0]) // 2], **named)
                raise wrong
            return real(path, *more, **named)
        setattr(owner, name, call)
        try:
            yield done
        finally:
            setattr(owner, name, real)
    in_new = lambda *names: lambda path: '.new' in path.parts and path.name.startswith(names)

    # --- A finished build that was half cleared away is none: the older one stays until a new one is built.
    for at, (how, wrong) in enumerate((('is stopped', KeyboardInterrupt()), ('is held up', PermissionError(13, 'It is in use')))):
        desk = Desk(archive, work / f'half{at}')
        theirs.ours(desk, None)
        desk.stamp, desk.during = 'newer', lambda output: put(desk.target / 'sdk/late.txt')
        code, said = desk.run()
        expect(code == 1 and 'late.txt' in said, 'built, and not put there', said)
        (desk.target / 'sdk/late.txt').unlink()
        desk.during = None
        with once('unlink', wrong, lambda path: in_new('TelemetryUXConfig.cmake')(path)) as done:
            code, said = desk.run('--without-canvas-painter')
        expect(code == 1 and done, f'the clearing away of it {how}', said)
        desk.during, desk.stamp = fails, 'third'
        code, said = desk.run()
        now = {name: data for name, data in tree(desk.target).items() if not name.startswith('.new/') and not name.endswith('.json')}
        expect(code == 1 and 'What was there before is as it was' in said and set(now.values()) == {b'older'} and len(now) == 3, 'the next build fails: the older one is whole', said + str(now))
        desk.during = None
        for _ in range(2):
            code, said = desk.run()
            expect(code == 0 and desk.whole('third'), 'and every start after that ends well', said)

    # --- What a stopped build has left, and is held while it is cleared away, is still ours by the next start.
    for at, what in enumerate(('a folder', 'a file that may only be read')):
        desk = Desk(archive, work / f'clear{at}')

        def stopped_with(output):
            if at:
                os.chmod(output / 'sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', 0o400)
            raise KeyboardInterrupt
        desk.during = stopped_with
        desk.run()
        desk.during = None
        time.sleep(3 * desk.tool.SLACK)
        with once('unlink' if at else 'rmdir', PermissionError(13, 'It is in use'), in_new('TelemetryConfig.cmake', 'Telemetry')) as done:
            code, said = desk.run()
        expect(code == 1 and done and 'could not be deleted' in said, f'{what} of a stopped build is held', said)
        time.sleep(3 * desk.tool.SLACK)
        code, said = desk.run()
        expect(code == 0 and desk.whole('first'), 'the next start does it', said)

    # --- Windows may keep what the Store's Python writes in a place of its own: then the client does not see the note, and it is said.
    if WINDOWS:
        private = work / 'Packages/PythonSoftwareFoundation.Python/LocalCache/Local'
        for at, (offered, outcome) in enumerate(((False, None), (True, None), (False, fails))):
            desk = Desk(archive, work / f'store{at}')
            desk.target = desk.root / ('Telemetry' if offered else 'Mine')
            desk.during, real = outcome, os.path.realpath
            os.path.realpath = lambda path, *more, **named: str(private / Path(path).relative_to(desk.home)) \
                if desk.home in Path(path).parents else real(path, *more, **named)
            try:
                code, said = desk.run()
            finally:
                os.path.realpath = real
            if outcome:
                expect(code == 1 and str(private / 'Telemetry/install.log') in said, 'the log is where it is said to be', said)
            elif offered:
                expect(code == 0 and 'It finds the libraries by itself.' in said, 'in the usual folder the client finds them all the same', said)
            else:
                expect(code == 0 and 'Microsoft Store' in said and f'press Its folder... and choose {desk.target}.' in said and 'by itself' not in said,
                       'elsewhere the client has to be shown them', said)
        desk = Desk(archive, work / 'store9')
        code, said = desk.run()
        expect('Microsoft Store' not in said and 'It finds the libraries by itself.' in said, 'and nothing of that is said where it is not so', said)

    # --- A second installation that is refused does not take the place of a whole one in the note.
    desk = Desk(archive, work / 'second')
    desk.target = desk.root / 'First'
    desk.run()
    noted, move, desk.target = (desk.home / 'Telemetry/libraries.json').read_bytes(), desk.tool.create_project.move, desk.root / 'Second'

    def refused_move(source, target):
        raise PermissionError(13, 'It is in use', str(source))
    desk.tool.create_project.move = refused_move
    code, said = desk.run()
    desk.tool.create_project.move = move
    expect(code == 1 and (desk.home / 'Telemetry/libraries.json').read_bytes() == noted and f'start this file again and type {desk.target}:' in said, 'nothing was changed, nor the note', said)
    code, said = desk.run(answers=[str(desk.target)])
    expect(code == 0 and f'Press Enter for {desk.root / "First"},' in said and 'Second' in (desk.home / 'Telemetry/libraries.json').read_text(encoding='utf8'), 'it is noted when it is whole', said)

    # --- No room for one of its own notes: said, and the next start is not in its own way.
    for at, name in enumerate(('made-by-install.json', 'built-files.json', 'ready.json', 'old-files.json')):
        desk = Desk(archive, work / f'room{at}')
        theirs.ours(desk, None)
        before, desk.stamp = tree(desk.target), 'newer'
        with once('write_text', OSError(28, 'No space left on device'), in_new(name)) as done:
            code, said = desk.run()
        now = {path: data for path, data in tree(desk.target).items() if not path.startswith('.new/')}
        expect(done and code == 1 and 'No space left on device' in said and now == before, f'no room for {name}: it is said, and nothing is changed', said)
        code, said = desk.run()
        expect(code == 0 and desk.whole('newer'), 'with room again it ends well', said)

    # --- Stopped at the very end, when the new ones are in their place.
    desk = Desk(archive, work / 'end')
    theirs.ours(desk, None)
    desk.stamp = 'newer'
    with once('unlink', KeyboardInterrupt(), in_new('built-files.json')) as done:
        code, said = desk.run()
    expect(code == 1 and done and 'The new libraries are in their place.' in said and 'as it was' not in said, 'stopped at the very end, it says what is so', said)
    builds, (code, said) = len(desk.builds), desk.run()
    expect(code == 0 and desk.whole('newer') and len(desk.builds) == builds, 'and the next start has nothing to build', said)

    # --- Something stands in .new itself when all of it is gone: it is marked again, so that the next start knows it.
    desk = Desk(archive, work / 'stands')
    theirs.ours(desk, None)
    desk.stamp = 'newer'
    with once('rmdir', PermissionError(13, 'It is in use'), lambda path: path.name == '.new') as done:
        code, said = desk.run()
    expect(code == 0 and done and 'could not be deleted' in said, 'installed, and .new is held', said)
    desk.stamp = 'third'
    code, said = desk.run('--again')
    expect(code == 0 and desk.whole('third'), 'the next start clears it away and goes on', said)

    # --- A .new that somebody else makes in the last moment is not ours, whatever its folders are called.
    desk = Desk(archive, work / 'moment')
    theirs.ours(desk, None)
    desk.stamp, usage, builds = 'newer', shutil.disk_usage, len(desk.builds)

    def meanwhile(path):
        put(desk.target / '.new/built/mine.txt', 'mine')
        return usage(path)
    shutil.disk_usage = meanwhile
    try:
        code, said = desk.run()
    finally:
        shutil.disk_usage = usage
    expect(code == 1 and len(desk.builds) == builds and (desk.target / '.new/built/mine.txt').is_file() and 'Nothing was changed' in said, 'it stays as it is', said)

    # --- A scanner that looks at a new note does not cost the finished build.
    if WINDOWS:
        desk = Desk(archive, work / 'scanner')
        with once('replace', PermissionError(13, 'It is in use'), lambda path: path.name == 'ready.json.part') as done:
            code, said = desk.run()
        expect(code == 0 and done and len(desk.builds) == 1 and desk.whole('first'), 'it is waited for', said)

    # --- A note that was cut short long after the build is not in the way of the next start.
    desk = Desk(archive, work / 'short')
    theirs.ours(desk, None)
    desk.stamp, desk.during = 'newer', lambda output: put(desk.target / 'sdk/late.txt')
    code, said = desk.run()
    (desk.target / 'sdk/late.txt').unlink()
    desk.during = None
    time.sleep(3 * desk.tool.SLACK)
    with once('write_text', OSError(28, 'No space left on device'), in_new('old-files.json')) as done:
        code, said = desk.run()
    expect(code == 1 and done and 'No space left on device' in said, 'no room for it', said)
    time.sleep(3 * desk.tool.SLACK)
    code, said = desk.run()
    expect(code == 0 and desk.whole('newer') and len(desk.builds) == 2, 'with room again it is put there, and nothing is built again', said)

    # --- What was in the way is named.
    desk = Desk(archive, work / 'named')

    def held_up(output):
        raise PermissionError(13, 'It is in use', str(output / 'held.obj'))
    desk.during = held_up
    code, said = desk.run()
    expect(code == 1 and 'It is in use' in said and 'held.obj' in said, 'the file that was held is named', said)

    # --- The archive in a folder that Qt's tools do not find: its sources are read from beside the build.
    if WINDOWS:
        strange = work / 'Завантаження' / archive.name
        shutil.copytree(archive, strange)
        os.utime(strange / 'telemetry-sdk/VERSION', (time.time() + 6 * 3600,) * 2)
        desk = Desk(strange, work / 'd')
        seen = []
        desk.during = lambda output: seen.append((Path(desk.builds[-1]['--sdk-source']) / 'VERSION').is_file())
        code, said = desk.run()
        expect(code == 0 and seen == [True] and desk.builds[-1]['--sdk-source'].isascii() and desk.builds[-1]['TMP'].isascii() and desk.whole('first'),
               'an archive in a folder with other letters', said)
    # --- Into the folder of the archive itself.
    own = work / 'own' / archive.name
    shutil.copytree(archive, own)
    desk = Desk(own, work / 'e')
    before = set(tree(own))
    desk.target = own
    code, said = desk.run()
    expect(code == 0 and set(tree(own)) - before == {'sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', 'ux/lib/cmake/TelemetryUX/TelemetryUXConfig.cmake', *desk.tool.ITEMS[2:]}
           and before <= set(tree(own)), 'into the folder of the archive', said)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--sdk', type=Path, default=ROOT.parent / 'telemetry-sdk', help='a telemetry-sdk checkout')
    parser.add_argument('--cobs', type=Path, default=ROOT.parent / 'cobs', help='a cobs checkout')
    parser.add_argument('--sdk-revision', help='another commit of the SDK than the pinned one')
    parser.add_argument('--work', type=Path, help='a new folder to keep what is made; else a temporary one')
    args = parser.parse_args()
    # What is checked has letters that a console may not have.
    sys.stdout.reconfigure(errors='replace')
    with contextlib.ExitStack() as stack:
        work = args.work or Path(stack.enter_context(tempfile.TemporaryDirectory(prefix='ta-', ignore_cleanup_errors=True)))
        work = Path(os.path.realpath(work))
        work.mkdir(parents=True, exist_ok=True)
        archive = archive_checks(args, work)
        started_checks(archive, work / 's')
        folder_checks(archive, work / 'f')
        theirs.checks(Desk, archive, work / 't', expect)
    print(f'The archive: {done} checks passed')


if __name__ == '__main__':
    main()
