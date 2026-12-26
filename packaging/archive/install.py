#!/usr/bin/env python3
"""Builds the libraries of this archive once and puts them where they can stay. MIT.

Install.bat and install.sh find a Python and start this. It looks for Qt, says all that is missing at once,
asks where to and has tools/install_packages.py build it beside: what was there before stays whole until
the new one is, and one that was stopped begins anew the next time. It changes no variable of the
environment, no PATH and no registry.

**Nothing is ever deleted or moved away that it did not put there.** What it has put there stands in
installed-files.json, each file with its SHA-256, and what it is making in a folder .new that it has marked. A
name says nothing: an sdk without that list, a file more in ours, one that was changed, a link, is somebody
else's, and then nothing is touched and it is said by name. Only what ordinary use leaves between ours is no
person's: what Python keeps of a script of ours, and what Windows hides in a folder (by_use). take_away() alone
deletes, file by file, and asks for each again.

One small file of this person's says where the libraries are; the Telemetry client looks there:

    %LOCALAPPDATA%\\Telemetry\\libraries.json on Windows, ~/.config/Telemetry/libraries.json on Linux
    { "format": 1, "libraries": "C:/Telemetry" }

With any argument it asks nothing: --to and --qt say what it would ask or look for."""
import argparse
import contextlib
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile
import textwrap
import threading
import time

UX = Path(__file__).absolute().parents[2]
HERE = UX.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(UX / 'tools'))
import create_project  # what a folder has to be for Qt, and how a file is moved into its place
import install_packages

WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
LEAST_QT = (6, 12)
# The names it uses in the folder of the libraries; installed.json goes last, for it says that the rest is there.
FILES = install_packages.FILES
ITEMS = ('sdk', 'ux', 'training-device' + EXE, FILES, 'installed.json')
# Where the new ones are built, in the folder itself: on the same disk, and allowed where it is. MARK says that
# this program made it, and by its time until when it was at work there: it is touched every BEAT seconds.
BESIDE, MARK = '.new', 'made-by-install.json'
PROGRAM = 'telemetry-ux/packaging/archive/install.py'
BEAT, SLACK = 1, 5
# What it makes in there: the packages, the old ones on their way out, and what only a build needs; and what it notes.
FOLDERS, NOTES, PART = ('built', 'old', 'sources', 'temporary'), ('ready.json', 'built-files.json', 'old-files.json'), '.part'
# The build puts names of up to 160 letters behind it, and Windows takes 259 in all.
LONGEST = 90
# A build took 60 MB for a while and 28 stay; with room for another compiler and an older installation beside it.
NEEDS_BYTES = 300_000_000
QT_PAGE = 'https://www.qt.io/download-qt-installer-oss'
PAGE = 'https://github.com/shpegun60/telemetry-ux/blob/v{version}/doc/YourDeviceIn15Minutes.md'


class Stop(Exception):
    """Nothing more is done, for a reason that is said."""


class InPlace(KeyboardInterrupt):
    """Stopped by the person when the new libraries were in their place already."""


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
        # As it is, whichever way it was typed: it is noted, and read from another folder.
        folder = install_packages.plain(folder)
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
    folders = [Path(each.strip('"')) for each in os.environ.get('PATH', '').split(os.pathsep) if each.strip('" ')]
    return [each for each in folders if each.is_absolute()]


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

def usual():
    return Path(os.environ.get('SystemDrive', 'C:') + '\\Telemetry') if WINDOWS else Path.home() / 'Telemetry'


def noted_folder():
    """The folder that this person's note names; None where there is none."""
    noted = read(settings() / 'libraries.json').get('libraries')
    # Nothing is asked of another computer, which may not answer.
    return Path(noted) if isinstance(noted, str) and os.path.isabs(noted) and not noted.startswith(('//', '\\\\')) else None


def proposed():
    """The folder of this person's libraries, while they are there, or built and not yet all in their place; else the usual one."""
    noted = noted_folder()
    return noted if noted and (list_of(noted) is not None or read(noted / BESIDE / 'ready.json')) else usual()


def read(file):
    """The object in a file of ours; {} for anything else, a link too."""
    try:
        if not stat.S_ISREG(file.lstat().st_mode):
            return {}
        found = json.loads(file.read_text(encoding='utf8'))
        return found if isinstance(found, dict) else {}
    except (OSError, ValueError):
        return {}


def folder_of(typed):
    """The folder that was typed, or the one offered, as a path; Stop with what is wrong with it."""
    typed = typed.strip().strip('"').strip() or str(proposed())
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
    if not create_project.may_write(there, folders_only=not path.exists()):
        raise Stop(f'You may not create files in {shown(there)}. Choose another folder.')
    only_ours(path)
    return path


# --- What is ours ---------------------------------------------------------------------------------------

def sums(listed):
    """{path: SHA-256} of a list of files, or None for one that this program cannot have written: it names nothing outside."""
    files = listed.get('files')
    if listed.get('format') != 1 or not isinstance(files, dict):
        return None
    for path, value in files.items():
        parts = path.split('/')
        if parts[0] not in ITEMS or any(part in ('', '.', '..') for part in parts) or re.search(r'[\\:]', path) \
                or not isinstance(value, str) or not re.fullmatch('[0-9a-f]{64}', value):
            return None
    return files


def list_of(folder):
    """The list of what was put into this folder, where it is an installation; None where it is not."""
    noted = read(folder / 'installed.json')
    if noted.get('format') != 1 or not all(isinstance(noted.get(name), str) for name in ('sdk', 'ux', 'qt')):
        return None
    return sums(read(folder / FILES))


def of_windows(name, info):
    """What Windows itself puts into a folder that somebody looks at, and hides; one that is not hidden is somebody's."""
    return WINDOWS and name in ('desktop.ini', 'Thumbs.db') and stat.S_ISREG(info.st_mode) and bool(info.st_file_attributes & stat.FILE_ATTRIBUTE_HIDDEN)


def by_use(path, place, info, files):
    """Whether it is one of the few files that ordinary use leaves between ours: tools/x/__pycache__/a.cpython-313.pyc beside our
    tools/x/a.py, which Python writes when the SDK's tool is run, and those of Windows."""
    kept = re.fullmatch(r'(.+/)__pycache__/([^/.]+)\.[\w-]+(\.opt-\w+)?\.pyc', path)
    if kept:
        with place.open('rb') as file:
            # Every version's mark ends so.
            return kept[1] + kept[2] + '.py' in files and file.read(4)[2:] == b'\r\n'
    return of_windows(path.rpartition('/')[2], info)


def listed(*lists):
    """Whether something is one of the files of these lists, byte for byte, or a folder of theirs, or left between them by use."""
    folders = {parent.as_posix() for files in lists for path in files for parent in Path(path).parents}
    files_of_all = {path for files in lists for path in files}

    def is_ours(path, place, info):
        if stat.S_ISDIR(info.st_mode):
            folder, _, name = path.rpartition('/')
            return path in folders or name == '__pycache__' and folder in folders
        if not stat.S_ISREG(info.st_mode):
            return False
        if path == FILES:
            return read(place).get('files') in lists
        known = {files[path] for files in lists if path in files}
        if not known:
            return by_use(path, place, info, files_of_all)
        return hashlib.sha256(place.read_bytes()).hexdigest() in known
    return is_ours


def changed(place, info):
    """When the system itself last saw this file change: made, written, replaced or renamed. The time that a file shows is no
    answer, for a copy and an archive bring theirs along, older or still to come."""
    if not WINDOWS:
        return info.st_ctime
    import ctypes
    from ctypes import wintypes
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    kernel.GetFileInformationByHandleEx.argtypes = (wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD)
    read_attributes, share_all, open_existing, a_folder_too_and_no_link, basic_info = 0x80, 0x7, 3, 0x02200000, 0
    handle = kernel.CreateFileW(str(place), read_attributes, share_all, None, open_existing, a_folder_too_and_no_link, None)
    if handle == wintypes.HANDLE(-1).value:
        return math.inf
    # Made, read, written, changed, in 100 ns since 1601; and the attributes.
    times = (ctypes.c_longlong * 5)()
    told = kernel.GetFileInformationByHandleEx(handle, basic_info, times, ctypes.sizeof(times))
    kernel.CloseHandle(wintypes.HANDLE(handle))
    if not told:
        return math.inf
    # A disk that does not keep it, FAT, says 0: then the later of the two that it has.
    return times[3] / 10_000_000 - 11_644_473_600 if times[3] else max(info.st_mtime, info.st_ctime)


def made_here(beside, until):
    """Whether something in .new, which is marked, is of this program: of what is finished, by its list; of what is half made,
    whether it was last changed while this program was at work."""
    old, built = (sums(read(beside / name)) or {} for name in ('old-files.json', 'built-files.json'))
    in_old, in_built = listed(old), listed(built)

    def is_ours(path, place, info):
        top, _, rest = path.partition('/')
        if not rest:
            if stat.S_ISDIR(info.st_mode):
                return top in FOLDERS
            if top.endswith(PART):
                # One that was cut short: there was no room for it.
                return top[:-len(PART)] in (MARK, *NOTES) and changed(place, info) <= until
            return top in (MARK, *NOTES) and bool(read(place))
        if top == 'old':
            return in_old(rest, place, info)
        if top == 'built' and built:
            return in_built(rest, place, info)
        return top in FOLDERS and changed(place, info) <= until
    return is_ours


def take_away(place, is_ours, path='', look=False):
    """Deletes what is_ours says is, and nothing else; look: nothing at all. What stays: [(place, whether it is ours)]. The one
    function here that deletes: each file is asked for in the moment it goes, and no link is followed."""
    try:
        info = place.lstat()
    except FileNotFoundError:
        return []
    if create_project.leads_elsewhere(info):
        return [(place, False)]
    try:
        if stat.S_ISDIR(info.st_mode):
            inside = sorted(place.iterdir())
            if not inside and not is_ours(path, place, info):
                return [(place, False)]
            stays = [each for name in inside for each in take_away(name, is_ours, f'{path}/{name.name}'.lstrip('/'), look)]
            if not stays and not look:
                place.rmdir()
            return stays
        if not is_ours(path, place, info):
            return [(place, False)]
        if not look:
            if not os.access(place, os.W_OK):
                os.chmod(place, 0o600)
            place.unlink()
        return []
    except OSError:
        # Held by a program, or not to be read: it is not known to be ours, and stays either way.
        return [(place, not look)]


def not_ours(folder):
    """What stands in the way in this folder and is not known as ours, and what is ours in it: (places, lists)."""
    beside, lists = folder / BESIDE, []
    if os.path.lexists(beside):
        marked = read(beside / MARK) if not create_project.leads_elsewhere(beside.lstat()) else {}
        if marked.get('program') != PROGRAM:
            return [beside], []
        until = (beside / MARK).stat().st_mtime + SLACK
        strange = [place for place, _ in take_away(beside, made_here(beside, until), look=True)]
        if strange:
            return strange, []
        lists += [files for files in (sums(read(beside / name)) for name in ('old-files.json', 'built-files.json')) if files]
    own = list_of(folder)
    lists += [own] if own else []
    is_ours = listed(*lists)
    return [place for item in ITEMS for place, _ in take_away(folder / item, is_ours, item, look=True)], lists


def only_ours(folder, then='Move it out, or choose another folder.'):
    """Stop, by name, when anything that would be replaced is not of this program."""
    if not folder.is_dir():
        return
    strange, lists = not_ours(folder)
    if strange:
        noted = read(folder / 'installed.json')
        if folder / 'installed.json' in strange and noted.get('format') == 1 and noted.get('ux'):
            raise Stop(f'The libraries in {shown(folder)} were put there by hand, by a version before 1.8.0, or their list was changed. Which files are '
                       'theirs is not known, so all of them stay as they are. Rename that folder, or choose another.')
        more = f', and {len(strange) - 1} more' if len(strange) > 1 else ''
        raise Stop(f'{shown(strange[0])}{more}: not put there by this installer, so nothing is changed or deleted in {shown(folder)}. {then}')
    # Into a folder of something else nothing is put; the archive itself may lie in it, or a build of ours that was stopped.
    others = [each for each in folder.iterdir() if each != HERE and each.name not in (BESIDE, *ITEMS) and not of_windows(each.name, each.lstat())]
    if others and folder != HERE and not lists and not (folder / BESIDE).is_dir():
        raise Stop(f'{shown(folder)} has other files in it, {others[0].name} for one. They stay as they are. Choose a folder of its own, '
                   f'{shown(folder / "Telemetry")} for one.')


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
    """Written beside and renamed: whoever reads it finds the old one or the new one. A file of that name that is not this note stays."""
    file = settings() / 'libraries.json'
    if os.path.lexists(file) and set(read(file)) != {'format', 'libraries'}:
        raise OSError(0, f'{shown(file)} is something else, and stays')
    number, beside = tempfile.mkstemp(prefix='libraries-', suffix='.json', dir=file.parent)
    try:
        with os.fdopen(number, 'w', encoding='utf8') as new:
            new.write(json.dumps({'format': 1, 'libraries': libraries.as_posix()}, indent=2) + '\n')
        os.replace(beside, file)
    except OSError:
        os.unlink(beside)
        raise


def kept_apart():
    """Whether Windows has put our settings into a place of the Store's Python, where no other program sees them: it does so with a
    folder that this Python is the first to make."""
    file, own = settings() / 'libraries.json', settings()
    seen = os.path.join(os.path.realpath(own.parent), own.name, file.name)
    return WINDOWS and os.path.normcase(os.path.realpath(file)) != os.path.normcase(seen)


def put_down(libraries):
    """The note, and what is so of it: whether the client finds the libraries by itself."""
    try:
        note(libraries)
        is_noted = not kept_apart()
    except OSError as error:
        say(f'Where they are could not be noted: {error.strerror}.')
        is_noted = False
    # In these two it looks in any case.
    if is_noted or libraries in (usual(), Path.home() / 'Telemetry'):
        return True
    if kept_apart():
        say('Where they are is noted, but the Python of the Microsoft Store keeps that to itself: the client does not see it.')
    return False


# --- The build, and into its place ----------------------------------------------------------------------

def wanted(kit, canvas):
    """What tells one installation from another: the commits, the Qt and what is in it."""
    revisions = read(HERE / 'revisions.json')
    return {'sdkRevision': revisions.get('telemetry-sdk', ''), 'uxRevision': revisions.get('telemetry-ux', ''),
            'cobsRevision': revisions.get('cobs', ''), 'qt': kit.folder.as_posix(), 'canvasPainter': canvas}


def the_same(folder, want):
    """Whether all of it is there, of the same commits and choices."""
    noted, files = read(folder / 'installed.json'), list_of(folder)
    return bool(want['uxRevision'] and files) and all(noted.get(key) == value for key, value in want.items()) \
        and all((folder / file).is_file() for file in files)


@contextlib.contextmanager
def at_work(beside):
    """While this lasts, the mark in .new is touched: what is made there later than that is somebody else's."""
    ended = threading.Event()

    def touch():
        while not ended.wait(BEAT):
            with contextlib.suppress(OSError):
                os.utime(beside / MARK)
    thread = threading.Thread(target=touch, daemon=True)
    thread.start()
    try:
        yield
    finally:
        ended.set()
        thread.join()
        with contextlib.suppress(OSError):
            os.utime(beside / MARK)


def jot(file, value):
    """One of the notes in .new, written beside and renamed: there is the whole of it or none, and nothing that was cut short."""
    beside = file.with_name(file.name + PART)
    try:
        beside.write_text(json.dumps(value) + '\n', encoding='utf8')
        # A scanner may hold a new file for a moment: Windows refuses until it lets go.
        for wait in (0.05, 0.1, 0.2, 0.4, 0.8, None):
            try:
                return os.replace(beside, file)
            except PermissionError:
                if not WINDOWS or wait is None:
                    raise
                time.sleep(wait)
    except OSError:
        with contextlib.suppress(OSError):
            beside.unlink()
        raise


def unmake(folders):
    """The folders that this start has made, the innermost first, as far as nothing is in them."""
    for folder in folders:
        try:
            folder.rmdir()
        except OSError:
            return


def once_more(target):
    """How to go on: 'start this file again', and what to type then, where Enter offers another folder."""
    return 'start this file again' + ('' if target is None or proposed() == target else f' and type {shown(target)}')


def swap(target):
    """The new ones into their place, the old ones out of it. All or none; and where that was cut off, the rest of it."""
    beside = target / BESIDE
    built, old = beside / 'built', beside / 'old'
    only_ours(target, f'Move it out and {once_more(target)}: the new libraries are built and only have to be put there.')
    try:
        if not old.is_dir():
            # What is old, and stays known as such when its own list has been moved.
            jot(beside / 'old-files.json', {'format': 1, 'files': list_of(target) or {}})
            old.mkdir()
    except OSError as error:
        raise Stop(f'The new libraries are built and could not be put in their place: {error.strerror}. Nothing was changed. When that is mended, '
                   f'{once_more(target)}.') from None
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
                   f'build with it, and {once_more(target)}: the new libraries are built and only have to be put there.') from None


def clear(target):
    """.new goes, as far as it is ours; and what stays is said."""
    beside = target / BESIDE
    is_ours = made_here(beside, time.time() + SLACK)
    inside, stays = [each for each in beside.iterdir() if each.name not in (MARK, *NOTES)] if beside.is_dir() else [], []
    # First what says that a build is whole, for from now on it is not. What says whose the rest is goes last, and the mark after
    # that, each only when nothing else has stayed: then the next start knows it. Deleting changes the time of a folder, so this is work too.
    with at_work(beside):
        for part in ([beside / 'ready.json'], inside, [beside / name for name in NOTES], [beside / MARK]):
            stays = stays or [each for place in part for each in take_away(place, is_ours, place.name)]
        if not stays:
            stays = take_away(beside, lambda path, *of: not path)  # itself, and nothing in it
            if stays and not any(beside.iterdir()):
                # Another program stands in it: empty, and marked again, it is known by the next start.
                with contextlib.suppress(OSError):
                    jot(beside / MARK, {'format': 1, 'program': PROGRAM})
    theirs, held = ([place for place, ours in stays if ours == which] for which in (False, True))
    if theirs:
        say(f'{shown(theirs[0])}{f", and {len(theirs) - 1} more," if len(theirs) > 1 else ""} was not put there by this installer, and stays there.')
    elif held:
        say(f'{shown(held[0])} is in use and could not be deleted. The next start does it, or you do.')
    return not stays


def build(target, kit, want, canvas):
    """The packages, whole, in target/.new/built. What an earlier start left there half made goes first."""
    beside = target / BESIDE
    if beside.is_dir() and not clear(target):
        raise Stop(f'{shown(beside)} is of an earlier start and has to go before a new one. Then start this file again.')
    free = shutil.disk_usage(create_project.first_there(target)).free
    if free < NEEDS_BYTES:
        raise Stop(f'{target.anchor} has {free / 1e6:.0f} MB free. The build needs {NEEDS_BYTES / 1e6:.0f} MB for a while.')
    made = [folder for folder in (target, *target.parents) if not folder.exists()]
    sources, log, environment = HERE, settings() / 'install.log', dict(os.environ)
    # Before all that is cleared away when it fails: a .new that somebody else has made meanwhile is not ours.
    try:
        beside.mkdir(parents=True)
    except OSError as error:
        unmake(made)
        raise Stop(f'{shown(beside)} could not be made: {error.strerror}. Nothing was changed.') from None
    try:
        jot(beside / MARK, {'format': 1, 'program': PROGRAM})
        with at_work(beside):
            # The compiler and Qt's tools read the sources where they lie, and Downloads may be in a folder called Користувач.
            if WINDOWS and (not str(HERE).isascii() or len(str(HERE)) > LONGEST):
                sources = beside / 'sources'
                sources.mkdir()
                for name in ('telemetry-sdk', 'telemetry-ux', 'cobs', 'revisions.json'):
                    copy = shutil.copytree if (HERE / name).is_dir() else shutil.copy2
                    copy(HERE / name, sources / name)
            # For this program and what it starts, and for nobody else.
            os.environ['PATH'] = os.pathsep.join([str(kit.folder / 'bin'), *map(str, kit.tools), environment.get('PATH', '')])
            for name in ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'CMAKE_PREFIX_PATH', 'CMAKE_GENERATOR', 'CMAKE_TOOLCHAIN_FILE'):
                os.environ.pop(name, None)
            if WINDOWS:
                (beside / 'temporary').mkdir()
                os.environ['TMP'] = os.environ['TEMP'] = str(beside / 'temporary')
            install_packages.UX = sources / 'telemetry-ux'
            install_packages.PIN = install_packages.UX / '.github/release-pair.json'
            install_packages.REVISIONS = sources / 'revisions.json'
            install_packages.main(['--qt', str(kit.folder), '--output', str(beside / 'built'), '--sdk-source', str(sources / 'telemetry-sdk'),
                                   '--recording-and-serial', '--cobs-root', str(sources / 'cobs'), '--log', str(log),
                                   *['--without-canvas-painter'] * (not canvas)])
            built = beside / 'built'
            install_packages.seal(built, {**read(built / 'installed.json'), **want}, [file for file in list_of(built) if file != 'installed.json'])
            jot(beside / 'built-files.json', read(built / FILES))
            jot(beside / 'ready.json', want)
    except (SystemExit, OSError) as error:
        clear(target)
        unmake(made)
        if isinstance(error, OSError):
            held = f': {shown(error.filename)}' if error.filename else ''
            raise Stop(f'It could not be built: {error.strerror or error}{held}.\nWhat was there before is as it was. When that is mended, {once_more(target)}.') from None
        # Where the file really is: the Store's Python may have been given a place of its own for it.
        raise Stop(f'{getattr(error, "title", None) or "It"} could not be built.\nWhat was there before is as it was. All that the compiler said is in\n'
                   f'{os.path.realpath(log)}\nIf you ask about it, send that file.') from None
    finally:
        os.environ.clear()
        os.environ.update(environment)


def changes(noted, want, said):
    """What will be otherwise than it was, in words, before anything is built. said: whether Qt Canvas Painter was asked for or against."""
    lines = []
    had, has = noted.get('canvasPainter', True), want['canvasPainter']
    if had != has:
        lines.append('They are built with Qt Canvas Painter now, as you said; they were without it. It is under the GPL or comes with a bought Qt.' if has else
                     'They are built without Qt Canvas Painter now, as you said; they were with it.')
    elif not has and said is None:
        lines.append('They stay without Qt Canvas Painter, as they were. --with-canvas-painter changes that.')
    if noted.get('qt') and noted['qt'] != want['qt']:
        gone = '' if is_kit(Path(noted['qt'])) else ', which is not there any more'
        lines.append(f'They were built for the Qt in {shown(noted["qt"])}{gone}. Now it is the one in {shown(want["qt"])}: build your programs anew with it.')
    return lines


def install(target, kit, canvas, said, again):
    want = wanted(kit, canvas)
    version = (UX / 'VERSION').read_text(encoding='ascii').strip()
    # Once more, now that nobody else is at it.
    only_ours(target)
    in_place = False
    try:
        # Built by an earlier start, and not put in their place, or not all of it: that is ended first.
        ready = read(target / BESIDE / 'ready.json')
        if ready and (ready == want or (target / BESIDE / 'old').is_dir()):
            swap(target)
            in_place = True
            clear(target)
        noted = read(target / 'installed.json')
        if the_same(target, want) and not again:
            say(f'Telemetry UX {version} is in {shown(target)} already, whole. Nothing is built again.')
            clear(target)
        else:
            in_place = False
            if noted:
                say(f'Telemetry UX {noted["ux"]} is in {shown(target)}. It stays until the new one is built.')
                for line in changes(noted, want, said):
                    say(line)
            say('The libraries are built from their sources now. This takes about 3 minutes on a fast computer, once.')
            print(flush=True)
            build(target, kit, want, canvas)
            # Before they are put there, that this folder is offered when it is cut off; but not in the place of a whole one.
            whole = noted_folder()
            if not whole or list_of(whole) is None:
                with contextlib.suppress(OSError):
                    note(target)
            swap(target)
            in_place = True
            clear(target)
        finds = put_down(target)
    except KeyboardInterrupt:
        if in_place:
            raise InPlace from None
        raise
    print(flush=True)
    say(f'Telemetry UX {version} is in {shown(target)}, for the Qt in {shown(kit.folder)}.')
    print(flush=True)
    say('What is next:\n'
        '- In the Telemetry client: Device, Your own Qt program. '
        + ('It finds the libraries by itself.\n' if finds else f'There press Its folder... and choose {shown(target)}.\n') +
        f'- By hand, step 2 of {PAGE.format(version=version)}\n'
        f'- No board yet? {shown(target / ITEMS[2])} is a thermostat to connect to.\n'
        'Keep the folder of this archive for the commands of the page; the libraries do not need it.')


def main(argv=None):
    parser = argparse.ArgumentParser(description='Builds Telemetry UX and SDK of this archive and puts them where they can stay.')
    parser.add_argument('--to', metavar='FOLDER', help='the folder for the libraries; without it the one they are in, else ' + str(usual()))
    parser.add_argument('--qt', type=Path, metavar='FOLDER', help='the Qt 6.12 kit; without it, it is looked for')
    painter = parser.add_mutually_exclusive_group()
    painter.add_argument('--without-canvas-painter', dest='canvas', action='store_false', default=None,
                         help='without Qt Canvas Painter, which is GPLv3 or bought: the processor draws the plots')
    painter.add_argument('--with-canvas-painter', dest='canvas', action='store_true',
                         help='with it, as at first; without a word it stays as it is in the libraries that are there')
    parser.add_argument('--again', action='store_true', help='build it, although the same is there already')
    parser.add_argument('--look', action='store_true', help='only say what is here and what is missing')
    arguments = sys.argv[1:] if argv is None else argv
    args = parser.parse_args(arguments)
    for stream in (sys.stdout, sys.stderr):
        # A folder may have a letter that the console does not.
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')
    target = None

    def chosen(folder):
        """(the Qt, whether with Qt Canvas Painter) for this folder: what the libraries in it stand on, unless it is said otherwise."""
        noted = read(folder / 'installed.json') if list_of(folder) is not None else {}
        canvas = noted.get('canvasPainter') is not False if args.canvas is None else args.canvas
        return find_qt(args.qt, Path(noted['qt']) if noted else None, canvas), canvas

    def missing(kit):
        words, good = qt_words(kit)
        if not good or args.look:
            say('This computer has all that is needed.' if good else 'This computer needs 1 more thing.')
            print(flush=True)
            say(f'ok  Python {sys.version_info[0]}.{sys.version_info[1]}')
            say(('ok  ' if good else '!   ') + words + ('' if good else '\n    ' + QT_PAGE))
            if not good:
                print(flush=True)
                say('Nothing is installed yet. Start this file again when it is there.')
        else:
            say(words)
        return not good
    try:
        if arguments and not args.look or args.to:
            target = folder_of(args.to or '')
        # Without a Qt it is of no use to ask where to.
        kit, canvas = chosen(target or proposed())
        if missing(kit):
            return 1
        if args.look:
            return 0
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
                continue
            # The libraries there may stand on another Qt than those of the folder that was offered.
            other, canvas = chosen(target)
            if not other or not other.whole() or other.folder != kit.folder:
                print(flush=True)
                if missing(other):
                    return 1
            kit = other
        print(flush=True)
        with alone():
            install(target, kit, canvas, args.canvas, args.again)
        return 0
    except Stop as stop:
        print(flush=True)
        say(str(stop))
        return 1
    except InPlace:
        print(flush=True)
        say(f'Stopped. The new libraries are in their place. {once_more(target).replace("start", "Start", 1)}: it clears up what is left.')
        return 1
    except KeyboardInterrupt:
        print(flush=True)
        moving = target and (target / BESIDE / 'old').is_dir()
        words = once_more(target).replace('start', 'Start', 1)
        say(f'Stopped while the new libraries were put in their place. {words}: it ends that.' if moving else
            f'Stopped. What was there before is as it was. {words} to begin anew.')
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
