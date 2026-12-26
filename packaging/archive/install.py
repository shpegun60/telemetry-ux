#!/usr/bin/env python3
"""Builds the libraries of this archive once and puts them where they can stay. MIT.

Install.bat and install.sh find a Python and start this. It looks for Qt, says all that is missing at once,
asks where to and has tools/install_packages.py build it beside: what was there before stays whole until
the new one is, and one that was stopped begins anew the next time. It changes no variable of the
environment, no PATH and no registry. One small file of this person's says where the libraries are; the
Telemetry client looks there:

    %LOCALAPPDATA%\\Telemetry\\libraries.json on Windows, ~/.config/Telemetry/libraries.json on Linux
    { "format": 1, "libraries": "C:/Telemetry" }

With any argument it asks nothing: --to and --qt say what it would ask or look for."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
import textwrap

UX = Path(__file__).absolute().parents[2]
HERE = UX.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(UX / 'tools'))
import create_project  # what a folder has to be for Qt, and how a file is moved into its place
import install_packages

WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
LEAST_QT = (6, 12)
# What is this program's in the folder of the libraries; the note goes last, for it says that the rest is there.
ITEMS = ('sdk', 'ux', 'training-device' + EXE, 'installed.json')
# Where the new ones are built, in the folder itself: on the same disk, and allowed where it is.
BESIDE = '.new'
# The build puts names of up to 160 letters behind it, and Windows takes 259 in all.
LONGEST = 90
# A build took 60 MB for a while and 28 stay; with room for another compiler and an older installation beside it.
NEEDS_BYTES = 300_000_000
QT_PAGE = 'https://www.qt.io/download-qt-installer-oss'
PAGE = 'https://github.com/shpegun60/telemetry-ux/blob/v{version}/doc/YourDeviceIn15Minutes.md'


class Stop(Exception):
    """Nothing more is done, for a reason that is said."""


def say(text=''):
    for line in text.split('\n'):
        print(textwrap.fill(line, 92, initial_indent='  ' if line else '', subsequent_indent='  ' + ' ' * (len(line) - len(line.lstrip())),
                            break_long_words=False, break_on_hyphens=False), flush=True)


def shown(path):
    return str(Path(path))


# --- Qt, by the rules of the Telemetry client's window (ProgramNeeds) -----------------------------------

def version_of(kit):
    file = kit / 'lib/cmake/Qt6/Qt6ConfigVersionImpl.cmake'
    found = re.search(r'set\(PACKAGE_VERSION "([\d.]+)"\)', file.read_text(encoding='utf8', errors='replace')) if file.is_file() else None
    return found[1] if found else ''


def numbers(version):
    return tuple(int(part) for part in re.findall(r'\d+', version))


def is_kit(folder):
    return (folder / 'lib/cmake/Qt6/Qt6Config.cmake').is_file()


def kits_in(folder):
    """The kits a folder means: it is one, or C:\\Qt\\6.12.0, or C:\\Qt. The newest version first."""
    if is_kit(folder):
        return [folder]
    if not folder.is_dir():
        return []
    # MSVC has not been tried; a kit that is named by itself is taken all the same.
    names = 'mingw*' if WINDOWS else 'gcc_*'
    kits = sorted(each for each in folder.glob(names) if is_kit(each))
    if kits:
        return kits
    versions = sorted((each for each in folder.iterdir() if re.fullmatch(r'6(\.\d+)+', each.name)), key=lambda each: numbers(each.name), reverse=True)
    return [kit for version in versions for kit in sorted(version.glob(names)) if is_kit(kit)]


def with_program(folders, *names):
    """The first of these folders that has one of these programs."""
    return next((folder for folder in folders for name in names if (folder / (name + EXE)).is_file()), None)


class Kit:
    """A Qt, with the tools to build for it, and what it lacks."""

    def __init__(self, folder, path, canvas=True):
        self.folder, self.version, self.lacks = folder, version_of(folder), []
        self.old = numbers(self.version)[:2] < LEAST_QT
        installer = folder.parents[1] if re.fullmatch(r'6(\.\d+)+', folder.parent.name) else None
        tools = installer / 'Tools' if installer else None
        self.place = installer or folder
        of_tools = lambda *names: [tools / name for name in names] if tools else []
        for module, words, wanted in (('Qt6SerialPort', 'Qt Serial Port', True), ('Qt6CanvasPainter', 'Qt Canvas Painter', canvas)):
            if wanted and not (folder / 'lib/cmake' / module / (module + 'Config.cmake')).is_file():
                self.lacks.append(words)
        compilers = []
        if WINDOWS and tools and tools.is_dir():
            # Qt says which GCC built it, and Tools has one for each: mingw1510_64 is 15.1.0, mingw810_64 is 8.1.0.
            made = folder / 'mkspecs/qconfig.pri'
            major = re.search(r'QT_GCC_MAJOR_VERSION\s*=\s*(\d+)', made.read_text(encoding='utf8', errors='replace')) if made.is_file() else None
            for each in sorted(tools.glob('mingw*'), reverse=True):
                digits = re.match(r'mingw(\d+)_', each.name)
                if digits and (not major or digits[1][:-2] == major[1]):
                    compilers.append(each / 'bin')
        self.tools = []
        msvc = folder.name.startswith('msvc')
        for words, folders, names in (('the compiler', compilers + path, ('g++', 'clang++', 'c++')),
                                      ('CMake', of_tools('CMake_64/bin', 'CMake/bin') + path, ('cmake',)),
                                      ('Ninja', of_tools('Ninja') + path, ('ninja',))):
            found = with_program(folders, *names)
            if found:
                self.tools.append(found)
            elif words != 'the compiler' or not msvc:
                self.lacks.append(words)

    def whole(self):
        return not self.old and not self.lacks


def path_folders():
    return [Path(each.strip('"')) for each in os.environ.get('PATH', '').split(os.pathsep) if each.strip('" ')]


def qt_roots():
    drive = Path(os.environ.get('SystemDrive', 'C:') + '\\') if WINDOWS else Path('/opt')
    given = [Path(each) for each in os.environ.get('CMAKE_PREFIX_PATH', '').split(os.pathsep) if each]
    return [drive / 'Qt', Path.home() / 'Qt', *given]


def find_qt(named, noted, canvas=True):
    """The kit to build with: the one named, the one the libraries there stand on, else the newest that is whole.
    None when there is no Qt; one that is old or not whole says so itself."""
    path = path_folders()
    if named:
        folders = kits_in(named)
        if not folders:
            raise Stop(f'There is no Qt in {shown(named)}. It is a kit, as C:\\Qt\\6.12.0\\mingw_64.' if WINDOWS else
                       f'There is no Qt in {shown(named)}. It is a kit, as ~/Qt/6.12.0/gcc_64.')
        return Kit(folders[0], path, canvas)
    if noted and is_kit(noted):
        kit = Kit(noted, path, canvas)
        if not kit.old:
            return kit
    folders = [kit for root in qt_roots() for kit in kits_in(root)] + [each.parent for each in path if each.name == 'bin' and is_kit(each.parent)]
    best = None
    for folder in dict.fromkeys(folders):
        kit = Kit(folder, path, canvas)
        if kit.whole():
            return kit
        if best is None or best.old and not kit.old:
            best = kit
    return best


def together(names):
    return names[0] if len(names) == 1 else ', '.join(names[:-1]) + ' and ' + names[-1]


def qt_words(kit):
    """The line about Qt, in the words of the client's window; and whether it is good."""
    if kit is None:
        return ('Qt 6.12: not found. In the Qt installer choose Qt 6.12 for MinGW, with Qt Serial Port and Qt Canvas Painter. '
                'MSVC has not been tried.' if WINDOWS else
                'Qt 6.12: not found. In the Qt installer choose Qt 6.12 for desktop, with Qt Serial Port and Qt Canvas Painter.'), False
    if kit.old:
        return (f'Qt 6.12: only {kit.version} is here. In the Qt installer add Qt 6.12' + ' for MinGW' * WINDOWS
                + f', with Qt Serial Port and Qt Canvas Painter; {kit.version} stays.'), False
    if kit.lacks:
        words = f'Qt {kit.version} is here without {together(kit.lacks)}. Add it in the Qt installer.'
        tools = [name for name in kit.lacks if name in ('the compiler', 'CMake', 'Ninja')]
        return words + (' Or: sudo apt install cmake ninja-build g++' if tools and not WINDOWS else ''), False
    return f'Qt {kit.version}, in {shown(kit.place)}', True


# --- Where to -------------------------------------------------------------------------------------------

def proposed():
    return Path(os.environ.get('SystemDrive', 'C:') + '\\Telemetry') if WINDOWS else Path.home() / 'Telemetry'


def read(file):
    try:
        found = json.loads(file.read_text(encoding='utf8'))
        return found if isinstance(found, dict) else {}
    except (OSError, ValueError):
        return {}


def is_installation(folder):
    return (folder / 'installed.json').is_file() or (folder / 'ux/lib/cmake/TelemetryUX').is_dir()


def folder_of(typed):
    """The folder that was typed, as a path; Stop with what is wrong with it."""
    typed = typed.strip().strip('"').strip()
    if not typed:
        return proposed()
    typed = os.path.expanduser(typed) if typed.startswith('~') else typed
    if WINDOWS and typed.startswith(('\\\\', '//')):
        raise Stop('Qt\'s tools do not build on a network path. Choose a folder on a drive of this computer.')
    if not os.path.isabs(typed) or WINDOWS and not re.match(r'[A-Za-z]:[\\/]', typed):
        raise Stop('Its path begins with a drive: C:\\Telemetry.' if WINDOWS else 'Its path begins with /, or with ~ for your own folder.')
    path = Path(os.path.normpath(typed))
    strange = next((part for part in path.parts if not part.isascii()), None)
    if WINDOWS and strange:
        raise Stop(f'Qt does not find a folder called {strange}. Its own tool takes only plain Latin letters. A space is fine.')
    if path == Path(path.anchor):
        raise Stop('Choose a folder on it, ' + shown(path / 'Telemetry') + ' for one.')
    try:
        path = create_project.checked_path(path, as_there=True)
    except (ValueError, OSError) as error:
        raise Stop(f'{shown(path)} cannot be taken. {error}.') from None
    if len(str(path)) > LONGEST and WINDOWS:
        raise Stop(f'This path is too long: Windows takes 259 letters, and the build needs most of them. {LONGEST} are the most here.')
    there = create_project.first_there(path)
    if not there.exists():
        raise Stop(f'There is no drive {there}')
    if path.exists() and not path.is_dir():
        raise Stop(f'{shown(path)} is a file.')
    if not create_project.may_write(there):
        raise Stop(f'You may not create files in {shown(there)}. Choose another folder.')
    # Into a folder of something else nothing is put; the archive itself may lie in it.
    others = [each.name for each in path.iterdir() if each != HERE and each.name not in (BESIDE, *ITEMS)] if path.is_dir() else []
    if others and path != HERE and not is_installation(path):
        raise Stop(f'{shown(path)} has other files in it. They stay as they are. Choose a folder of its own, {shown(path / "Telemetry")} for one.')
    return path


# --- One at a time, and the note ------------------------------------------------------------------------

def settings():
    """This person's own folder for what programs keep, where the client looks too."""
    if WINDOWS:
        return Path(os.environ.get('LOCALAPPDATA') or Path.home() / 'AppData/Local') / 'Telemetry'
    return Path(os.environ.get('XDG_CONFIG_HOME') or Path.home() / '.config') / 'Telemetry'


@contextlib.contextmanager
def alone():
    """Only one installation at a time; the system lets go of it however the program ends."""
    folder = settings()
    folder.mkdir(parents=True, exist_ok=True)
    with (folder / 'install.lock').open('a+') as file:
        try:
            if WINDOWS:
                import msvcrt
                file.seek(0)
                msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise Stop('This installation runs already, in another window. Let it end there.') from None
        yield


def note(libraries):
    """Written beside and renamed: whoever reads it finds the old one or the new one."""
    file = settings() / 'libraries.json'
    beside = file.with_name(file.name + '.new')
    beside.write_text(json.dumps({'format': 1, 'libraries': libraries.as_posix()}, indent=2) + '\n', encoding='utf8')
    os.replace(beside, file)


# --- The build, and into its place ----------------------------------------------------------------------

def wanted(kit, canvas):
    """What tells one installation from another: the commits, the Qt and what is in it."""
    revisions = read(HERE / 'revisions.json')
    return {'sdkRevision': revisions.get('telemetry-sdk', ''), 'uxRevision': revisions.get('telemetry-ux', ''),
            'cobsRevision': revisions.get('cobs', ''), 'qt': kit.folder.as_posix(), 'canvasPainter': canvas}


def the_same(folder, want):
    noted = read(folder / 'installed.json')
    return bool(want['uxRevision']) and all(noted.get(key) == value for key, value in want.items()) and all((folder / item).exists() for item in ITEMS)


def remove(folder):
    """A folder with all in it; a file of it that is held or read-only does not stop the rest."""
    def once_more(act, path, _):
        with contextlib.suppress(OSError):
            os.chmod(path, 0o700)
            act(path)
    if folder.exists():
        shutil.rmtree(folder, onerror=once_more)
    return not folder.exists()


def swap(target):
    """The new ones into their place, the old ones out of it. All or none; and where that was cut off, the rest of it."""
    built, old = target / BESIDE / 'built', target / BESIDE / 'old'
    old.mkdir(exist_ok=True)
    moved = []
    try:
        for item in ITEMS:
            if not (built / item).exists():
                continue  # in its place since the last time
            for source, place in ((target / item, old / item), (built / item, target / item)):
                if source.exists():
                    create_project.move(source, place)
                    moved.append((place, source))
    except OSError as error:
        for source, place in reversed(moved):
            create_project.move(source, place)
        held = getattr(error, 'filename', None) or str(target)
        raise Stop(f'{shown(held)} is in use, so nothing was changed. Close the training device, Qt Creator and the programs that you '
                   'build with it, and start this file again: the new libraries are built and only have to be put there.') from None


def build(target, kit, want, canvas):
    """The packages, whole, in target/.new/built; what an earlier start left of them is taken when it is the same."""
    beside = target / BESIDE
    ready = beside / 'ready.json'
    if read(ready) == want:
        return
    if not remove(beside):
        raise Stop(f'{shown(beside)}, left by an earlier start, cannot be removed: a program holds a file in it. Close it and start this file again.')
    free = shutil.disk_usage(create_project.first_there(target)).free
    if free < NEEDS_BYTES:
        raise Stop(f'{target.anchor} has {free / 1e6:.0f} MB free. The build needs {NEEDS_BYTES / 1e6:.0f} MB for a while.')
    beside.mkdir(parents=True)
    sources = HERE
    # The compiler and Qt's tools read the sources where they lie, and Downloads may be in a folder called Користувач.
    if WINDOWS and (not str(HERE).isascii() or len(str(HERE)) > LONGEST):
        sources = beside / 'sources'
        for name in ('telemetry-sdk', 'telemetry-ux', 'cobs', 'revisions.json'):
            copy = shutil.copytree if (HERE / name).is_dir() else shutil.copy2
            sources.mkdir(exist_ok=True)
            copy(HERE / name, sources / name)
    environment = dict(os.environ)
    try:
        # For this program and what it starts, and for nobody else.
        os.environ['PATH'] = os.pathsep.join([str(kit.folder / 'bin'), *map(str, kit.tools), environment.get('PATH', '')])
        for name in ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'CMAKE_PREFIX_PATH', 'CMAKE_GENERATOR', 'CMAKE_TOOLCHAIN_FILE'):
            os.environ.pop(name, None)
        if WINDOWS:
            (beside / 'temporary').mkdir()
            os.environ['TMP'] = os.environ['TEMP'] = str(beside / 'temporary')
        log = settings() / 'install.log'
        install_packages.UX = sources / 'telemetry-ux'
        install_packages.PIN = install_packages.UX / '.github/release-pair.json'
        install_packages.REVISIONS = sources / 'revisions.json'
        options = ['--qt', str(kit.folder), '--output', str(beside / 'built'), '--sdk-source', str(sources / 'telemetry-sdk'),
                   '--recording-and-serial', '--cobs-root', str(sources / 'cobs'), '--log', str(log)]
        try:
            install_packages.main(options + ['--without-canvas-painter'] * (not canvas))
        except SystemExit as error:
            remove(beside)
            raise Stop(f'It could not be built. {error}.\nWhat was there before is as it was. All that the compiler said is in\n{shown(log)}\n'
                       'If you ask about it, send that file.') from None
    finally:
        os.environ.clear()
        os.environ.update(environment)
    noted = beside / 'built/installed.json'
    noted.write_text(json.dumps({**read(noted), **want}, indent=2) + '\n', encoding='utf8')
    ready.write_text(json.dumps(want), encoding='utf8')


def install(target, kit, canvas, again):
    want = wanted(kit, canvas)
    version = (UX / 'VERSION').read_text(encoding='ascii').strip()
    before = read(target / 'installed.json').get('ux', '')
    # Cut off while the new ones were put in their place: that is ended first, whatever is asked.
    if (target / BESIDE / 'old').is_dir() and (target / BESIDE / 'ready.json').is_file():
        swap(target)
        remove(target / BESIDE)
    if the_same(target, want) and not again:
        say(f'Telemetry UX {version} is in {shown(target)} already, whole. Nothing is built again.')
    else:
        if before:
            say(f'Telemetry UX {before} is in {shown(target)}. It stays until the new one is built.')
        say('The libraries are built from their sources now. This takes about 3 minutes on a fast computer, once.')
        print(flush=True)
        build(target, kit, want, canvas)
        swap(target)
    if not remove(target / BESIDE):
        say(f'{shown(target / BESIDE)} could not be removed. You may delete it.')
    try:
        note(target)
    except OSError as error:
        say(f'Where they are could not be noted ({error.strerror}). In the client\'s window press Its folder... and choose {shown(target)}.')
    print(flush=True)
    say(f'Telemetry UX {version} is in {shown(target)}, for the Qt in {shown(kit.folder)}.')
    print(flush=True)
    say('What is next:\n'
        '- In the Telemetry client: Device, Your own Qt program. It finds the libraries by itself.\n'
        f'- By hand, step 2 of {PAGE.format(version=version)}\n'
        f'- No board yet? {shown(target / ITEMS[2])} is a thermostat to connect to.\n'
        'Keep the folder of this archive for the commands of the page; the libraries do not need it.')


def main(argv=None):
    parser = argparse.ArgumentParser(description='Builds Telemetry UX and SDK of this archive and puts them where they can stay.')
    parser.add_argument('--to', metavar='FOLDER', help=f'the folder for the libraries ({proposed()})')
    parser.add_argument('--qt', type=Path, metavar='FOLDER', help='the Qt 6.12 kit; without it, it is looked for')
    parser.add_argument('--without-canvas-painter', action='store_true',
                        help='without Qt Canvas Painter, which is GPLv3 or bought: the processor draws the plots')
    parser.add_argument('--again', action='store_true', help='build it, although the same is there already')
    parser.add_argument('--look', action='store_true', help='only say what is here and what is missing')
    arguments = sys.argv[1:] if argv is None else argv
    args = parser.parse_args(arguments)
    for stream in (sys.stdout, sys.stderr):
        # A folder may have a letter that the console does not.
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')
    canvas, target = not args.without_canvas_painter, None
    try:
        target = folder_of(args.to) if args.to else None
        noted = read((target or proposed()) / 'installed.json').get('qt')
        kit = find_qt(args.qt, Path(noted) if noted else None, canvas)
        words, good = qt_words(kit)
        if not good or args.look:
            say('This computer has all that is needed.' if good else 'This computer needs 1 more thing.')
            print(flush=True)
            say(f'ok  Python {sys.version_info[0]}.{sys.version_info[1]}')
            say(('ok  ' if good else '!   ') + words + ('' if good else '\n    ' + QT_PAGE))
            if not good:
                print(flush=True)
                say('Nothing is installed yet. Start this file again when it is there.')
            return 0 if good else 1
        say(words)
        while target is None and arguments:
            target = folder_of('')
        while target is None:
            print(flush=True)
            say('Where shall the libraries be? They stay there; your programs point to them.')
            try:
                typed = input(f'  Press Enter for {proposed()}, or type another folder: ')
            except EOFError:
                raise Stop('Nothing was installed.') from None
            try:
                target = folder_of(typed)
            except Stop as stop:
                say(str(stop))
        print(flush=True)
        with alone():
            install(target, kit, canvas, args.again)
        return 0
    except Stop as stop:
        print(flush=True)
        say(str(stop))
        return 1
    except KeyboardInterrupt:
        print(flush=True)
        moving = target and (target / BESIDE / 'old').is_dir()
        say('Stopped while the new libraries were put in their place. Start this file again: it ends that.' if moving else
            'Stopped. What was there before is as it was. Start this file again to begin anew.')
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
