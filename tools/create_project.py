#!/usr/bin/env python3
"""Create a complete installed-package QML or Web application. MIT.

With --json it answers to a program: one object on stdout with the state by a fixed
name (STATES), its facts and the words for a person, as the SDK's telemetry_codegen does.

A program for a device of one's own (--target qt-device) is said beforehand with --plan and
is there whole or not at all. What its window shows is decided in device_program.py beside
this file, from the device's description. doc/ProjectStarter.md has the options and the answers."""
import argparse
import errno
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import stat
import sys
import tarfile
import time

# A plan writes nothing, no compiled Python either.
sys.dont_write_bytecode = True
# With python -I, as a window starts it, the folder of this file is not looked in.
sys.path.insert(0, str(Path(__file__).absolute().parent))
import device_program


ROOT = Path(__file__).absolute().parents[1]
QML = ('CMakeLists.txt', 'Device.hpp', 'main.cpp', 'Main.qml')
QT_CONNECTION = ('CMakeLists.txt', 'main.cpp', 'Main.qml')
QT_DEVICE = ('.gitignore', 'CMakeLists.txt', 'CMakePresets.json', 'Device.qml', 'Heating.cpp', 'Heating.hpp',
             'Main.qml', 'Rules.js', 'main.cpp')
# The device a program is for when nobody says which: the training thermostat, and what of it is shown.
TRAINING = 'examples/training_device/descriptor.bin'
TRAINING_FIELDS = ('room/Temperature', 'room/Limit')
QT_TARGETS = ('qt-device', 'dynamic-qml', 'qt-connection')
WEB = ('prepare.py', 'serve.py', 'DeviceApp.js', 'index.html', 'favicon.svg',
       'native/CMakeLists.txt', 'native/Device.hpp', 'native/Peer.cpp')
RESERVED = {'con', 'prn', 'aux', 'nul', 'clock$'} | {
    prefix + str(index) for prefix in ('com', 'lpt') for index in range(1, 10)}
# What CMake, Qt and the library call something of their own: a program of that name does not build.
TAKEN = {**dict.fromkeys(('all', 'clean', 'depend', 'help', 'install', 'package', 'package_source', 'preinstall', 'test',
                          'edit_cache', 'rebuild_cache'), 'cmake'),
         **dict.fromkeys(('qt', 'qtcore', 'qtqml', 'qtquick'), 'qt'), **dict.fromkeys(('telemetry', 'telemetrydark'), 'telemetry')}


# What becomes of it, by names that stay; a window has its own words for each.
STATES = ('created', 'ready', 'already-there', 'bad-name', 'name-taken', 'folder-there', 'folder-letters', 'not-permitted',
          'disk-full', 'not-a-description', 'no-such-field', 'too-many-fields', 'no-library', 'library-older',
          'library-without-serial', 'not-a-program', 'refused', 'failed')


class Refused(ValueError):
    """A refusal that a program may want to tell apart from the others ('refused')."""

    def __init__(self, state, words, **facts):
        assert state in STATES
        super().__init__(words)
        self.state, self.facts = state, facts


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encoded(value):
    return (json.dumps(value, indent=2, sort_keys=True) + '\n').encode('utf8')


def leads_elsewhere(info):
    """A link or a junction. A folder that OneDrive keeps is marked as a reparse point too, and is where it stands."""
    names_another = 0x20000000
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, 'st_file_attributes', 0) & 0x400
                                              and getattr(info, 'st_reparse_tag', names_another) & names_another)


def checked_path(value, *, exists=False, as_there=False):
    """Keep lexical paths; do not silently accept links or differently-cased aliases. as_there: where the system does not
    tell c:\\projects from C:\\Projects, a folder is taken by the name it has."""
    raw = os.fspath(value)
    if not raw or any(ord(char) < 32 for char in raw) or any(char in raw for char in ';$'):
        raise ValueError('Paths must not contain control characters, semicolons or dollar signs')
    if '..' in raw.replace('\\', '/').split('/') or raw.startswith('\\\\'):
        raise ValueError('Parent traversal and network paths are not accepted')
    path = Path(raw).absolute()
    parent = Path(path.anchor)
    for part in path.parts[1:]:
        if part.endswith(('.', ' ')) or part.split('.')[0].casefold() in RESERVED:
            raise ValueError('Reserved or ambiguous path component: ' + part)
        if any(char in part for char in '<>:"|?*'):
            raise ValueError('Unsupported path component: ' + part)
        if parent.exists():
            if not parent.is_dir():
                raise ValueError('Path parent is not a directory: ' + str(parent))
            matches = [entry.name for entry in parent.iterdir()
                       if entry.name.casefold() == part.casefold()]
            if as_there and len(matches) == 1 and matches != [part] and (parent / part).exists():
                part = matches[0]
            elif matches and matches != [part]:
                raise ValueError('Case alias is not accepted: ' + str(parent / part))
        parent /= part
        try:
            info = parent.lstat()
        except FileNotFoundError:
            continue
        if leads_elsewhere(info):
            raise ValueError('Symlink or reparse path is not accepted: ' + str(parent))
    path = parent if as_there else path
    if exists and not path.exists():
        raise ValueError('Input does not exist: ' + str(path))
    return path


def plain_letters(path, windows=os.name == 'nt'):
    """Qt's qmlimportscanner does not find a folder of such a name on Windows, and says something else."""
    strange = next((part for part in path.parts if not part.isascii()), None)
    if windows and strange:
        drive = os.environ.get('SystemDrive', 'C:')
        raise Refused('folder-letters', '"' + strange + '" has letters other than plain Latin, and Qt\'s own tool does not '
                      'find such a folder on Windows. Choose another place, C:/Projects for one; a space in the name is fine',
                      part=strange, propose=drive + '\\Projects')


def uri(name):
    """The program's QML module: a word that begins with a capital, so that on Linux its folder in the
    build is not the program's own file."""
    word = name.replace('-', '_')
    return word[0].upper() + word[1:]


def overlaps(left, right):
    left_parts = tuple(part.casefold() for part in left.parts)
    right_parts = tuple(part.casefold() for part in right.parts)
    size = min(len(left_parts), len(right_parts))
    return left_parts[:size] == right_parts[:size]


def package(path, expected):
    if not path.is_file():
        raise ValueError('Package must be an existing npm tarball: ' + str(path))
    with tarfile.open(path, 'r:gz') as archive:
        entries = [item for item in archive.getmembers() if item.name == 'package/package.json']
        if len(entries) != 1 or not entries[0].isfile() or entries[0].size > 65536:
            raise ValueError('Package requires one bounded package/package.json')
        with archive.extractfile(entries[0]) as stream:
            metadata = json.load(stream)
        if not isinstance(metadata, dict):
            raise ValueError('Package metadata must be a JSON object')
        if metadata.get('name') != expected or not re.fullmatch(r'1\.\d+\.\d+', str(metadata.get('version'))):
            raise ValueError('Expected a ' + expected + ' package of version 1.x')
    return sha(path.read_bytes())


def installed(path, package):
    if not path.is_dir():
        raise ValueError('Installed prefix must be a directory: ' + str(path))
    # GNUInstallDirs uses lib, lib64 or lib/<architecture> on supported hosts.
    # Inspect only those package locations, never an arbitrary recursive match.
    suffix = 'cmake/' + package + '/' + package + 'Config.cmake'
    candidates = [path / 'lib' / suffix, path / 'lib64' / suffix]
    candidates += sorted(path.glob('lib/*/' + suffix))
    candidates = [candidate for candidate in candidates if candidate.is_file()]
    if len(candidates) != 1:
        raise Refused('no-library', 'Installed prefix must contain exactly one supported ' + package +
                      'Config.cmake: ' + str(path), library=package, folder=str(path))
    return checked_path(candidates[0], exists=True).parent


def installed_qt(path):
    # Qt SDKs use lib/cmake; system Linux packages commonly use lib/<triplet>/cmake.
    candidates = [path / 'lib/cmake/Qt6/Qt6Config.cmake', path / 'lib64/cmake/Qt6/Qt6Config.cmake']
    candidates += sorted(path.glob('lib/*/cmake/Qt6/Qt6Config.cmake'))
    candidates = [candidate for candidate in candidates if candidate.is_file()]
    if len(candidates) != 1:
        raise Refused('no-library', '--qt-prefix must contain exactly one supported installed Qt6Config.cmake',
                      library='Qt6', folder=str(path))
    return checked_path(candidates[0], exists=True).parent


def wrapper(script, defaults):
    return ('''#!/usr/bin/env python3
"""Run this project's maintained application entry point. MIT."""
import json
from pathlib import Path
import runpy
import sys

HERE = Path(__file__).resolve().parent
options = json.loads((HERE / 'project-options.json').read_text(encoding='utf8'))
arguments = list(sys.argv[1:])
''' + defaults + '''
sys.argv = [str(HERE / ''' + repr(script) + '''), *arguments]
runpy.run_path(sys.argv[0], run_name='__main__')
''').encode('utf8')


def cmake_presets(options):
    # Only the Qt targets receive a preset; the projects they copy need 3.25.
    return encoded({
        'version': 3, 'cmakeMinimumRequired': {'major': 3, 'minor': 25, 'patch': 0},
        'configurePresets': [{'name': 'local', 'generator': 'Ninja',
            'binaryDir': '${sourceDir}/build', 'cacheVariables': {
                'CMAKE_BUILD_TYPE': 'Release', 'CMAKE_FIND_USE_PACKAGE_REGISTRY': False,
                'CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY': False,
                'CMAKE_PREFIX_PATH': ';'.join(options[key] for key in ('sdk_prefix', 'ux_prefix', 'qt_prefix'))}}],
        'buildPresets': [{'name': 'local', 'configurePreset': 'local', 'jobs': 2}]})


def user_presets(name, options, preset='here', whole=False):
    """The paths of this computer, in a file that git does not take: .gitignore names it. whole: the project
    has no preset 'debug' to stand on, so this one says how it is built too."""
    build = {'generator': 'Ninja', 'binaryDir': '${sourceDir}/build'} if whole else {'inherits': 'debug'}
    return encoded({
        'version': 6,
        'configurePresets': [{'name': preset, 'displayName': name + ' on this computer', **build,
            'cacheVariables': {**({'CMAKE_BUILD_TYPE': 'Debug'} if whole else {}), 'CMAKE_PREFIX_PATH': ';'.join(
                Path(options[key]).as_posix() for key in ('sdk_prefix', 'ux_prefix', 'qt_prefix'))}}],
        'buildPresets': [{'name': preset, 'configurePreset': preset}]})


def next_steps(output, name, options):
    if not options:
        return ('Next, with the folders of the installed SDK, UX and Qt: cmake -S ' + str(output) + ' -B '
                + str(output / 'build') + ' -G Ninja "-DCMAKE_PREFIX_PATH=<sdk>;<ux>;<qt>"')
    return '\n'.join(('Next:', '  cd ' + str(output), '  cmake --preset here', '  cmake --build --preset here',
                      '  ' + str(Path('build') / name.lower()), 'Or open its CMakeLists.txt in Qt Creator.'))


def render(target, name, options):
    files, templates = {}, {}

    def copy(relative):
        source = checked_path(ROOT / relative, exists=True)
        if not source.is_file() or source.stat().st_size > 1024 * 1024:
            raise ValueError('Template is not a bounded ordinary file: ' + relative)
        data = source.read_bytes()
        templates[relative] = sha(data)
        return data

    if target == 'dynamic-qml':
        for file in QML:
            files[file] = copy('examples/dynamic_qml/' + file)
        old = b'project(TelemetryOwnDynamicQml LANGUAGES CXX)'
        if files['CMakeLists.txt'].count(old) != 1:
            raise ValueError('QML template project declaration changed; update the creator')
        files['CMakeLists.txt'] = files['CMakeLists.txt'].replace(
            old, ('project(' + name + ' LANGUAGES CXX)').encode('ascii'))
        files['Main.qml'] = files['Main.qml'].replace(b'My Telemetry device', name.encode('ascii'))
        if options:
            files['CMakePresets.json'] = cmake_presets(options)
        instructions = '''Use CMake 3.25+, Ninja and a matching C++20 Qt 6.12+ kit.
Open CMakeLists.txt in Qt Creator with the same Qt/compiler kit as your installed packages.
Set CMAKE_PREFIX_PATH to the matching SDK, UX and Qt prefixes if no preset was supplied.
With supplied prefixes: `cmake --preset local` then `cmake --build --preset local`.
Run the `telemetry_dynamic_example` target (add `.exe` on Windows).

Press Refresh in both panels. Enable Allow changes in one panel, choose Edit,
change gain and Apply. Enter is not required. Apply displays a separate actual
device readback; the sibling is invalidated until you explicitly Refresh it.
Change Device.hpp for your Model and Main.qml for your own composition.

Installed SDK components: core, workbench, encoded_backend, encoded_server.
Install UX with TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR=ON and link
TelemetryUX::dynamic_configurator. Generated DTOs, Python and the Inspector
application sources are not required to build or run this application.

The example owns a small local native Encoded loop. For a real connection keep
your one admitted Workbench/transport owner and call binding.poll() after its
progress. Panels own independent selection, draft, snapshot and response state;
they share that owner's one DynamicClient/FIFO. Removing a panel does not close
the connection. Retire/drain/poll before destroying native backing; read the
lifetime comments in main.cpp before substituting an asynchronous transport.
'''
    elif target == 'qt-connection':
        for file in QT_CONNECTION:
            files[file] = copy('examples/qt_connection/' + file)
        old = b'project(TelemetryQtConnection LANGUAGES CXX)'
        if files['CMakeLists.txt'].count(old) != 1:
            raise ValueError('Qt connection template project declaration changed; update the creator')
        files['CMakeLists.txt'] = files['CMakeLists.txt'].replace(
            old, ('project(' + name + ' LANGUAGES CXX)').encode('ascii'))
        files['Main.qml'] = files['Main.qml'].replace(
            b'Telemetry - one TCP connection, two panels',
            name.encode('ascii') + b' - one TCP connection, two panels')
        if options:
            files['CMakePresets.json'] = cmake_presets(options)
        instructions = '''Use CMake 3.25+, Ninja and a matching C++20 Qt 6.12+ kit.
Open CMakeLists.txt in Qt Creator with the same Qt/compiler kit as your installed packages.
Set CMAKE_PREFIX_PATH to the matching SDK, UX and Qt prefixes if no preset was supplied.
With supplied prefixes: `cmake --preset local` then `cmake --build --preset local`.
Run the `telemetry-qt-connection` target (add `.exe` on Windows).

Install the SDK with its optional qt_connection component and UX with
TELEMETRY_UX_BUILD_QT_CONNECTION=ON. Link TelemetryUX::qt_connection; Qt 6.12+
Core, Network, Gui, Qml, Quick and QuickControls2 are required by this application.
Python, generated DTOs and private Inspector sources are not runtime dependencies.

Connect to your matching device, or start an existing Telemetry Inspector binary
with `telemetry-inspector-qml --serve-demo 5577` in another terminal. That local
demo is read-only; installing this starter does not install a server or firmware.
Enter its host/port and press Connect. The initial address is 127.0.0.1:5577.
Both Configurator panels expose their own endpoint navigation and share one
ConnectionSession, DynamicClient and FIFO, while
keeping independent selection, draft, snapshot and response state. There is no
application-owned transport pump, Descriptor indexing or second connection.
Change Main.qml to compose your own panels; call presentation.createProvider()
for another panel. A provider borrows the connection and does not close it.

This explicitly selects the exclusive Resource-bootstrap/Encoded TCP reference
profile, not arbitrary TCP or UART. Use a matching trusted server. A fresh full
bootstrap from the same peer supplies remote supersession under that server's
contract; socket closure alone does not prove remote retirement. Authentication,
authorization, TLS and firmware networking belong to your application.

Read-only is the initial panel policy. The example host permits explicit changes;
the configuration panel still requires its Allow changes checkbox. Write uses
actual device readback. Disconnect retains terminal mutation facts, including
OutcomeUnknown; reconnect is explicit and never replays a mutation. Remove panels
freely. Destroy the connection outside a custom native callback stack; use
deleteLater() there. Ordinary Qt UI notifications arrive after native processing.
'''
    else:
        for file in WEB:
            relative = 'examples/web_device_starter/' + file
            files[relative] = copy(relative)
        for file in ('serve.py', 'serve_ws.py'):
            relative = 'examples/web_demo/' + file
            files[relative] = copy(relative)
        files['tools/export_web_assets.py'] = copy('tools/export_web_assets.py')
        files['examples/web_device_starter/index.html'] = files[
            'examples/web_device_starter/index.html'].replace(b'My Telemetry Device', name.encode('ascii'))
        files['prepare.py'] = wrapper('examples/web_device_starter/prepare.py', '''
for key in ('sdk_prefix', 'sdk_package', 'ux_package'):
    option = '--' + key.replace('_', '-')
    if key in options and not any(item == option or item.startswith(option + '=') for item in arguments):
        arguments += [option, options[key]]
if not any(item == '--output' or item.startswith('--output=') for item in arguments):
    arguments += ['--output', str(HERE.with_name(HERE.name + '-prepared'))]
''')
        files['serve.py'] = wrapper('examples/web_device_starter/serve.py', '''
if not any(item == '--prepared' or item.startswith('--prepared=') for item in arguments):
    arguments += ['--prepared', str(HERE.with_name(HERE.name + '-prepared'))]
''')
        instructions = '''Change examples/web_device_starter/native/Device.hpp for your own Model.
Change examples/web_device_starter/index.html and DeviceApp.js for presentation.
The maintained local transport lives in examples/web_demo; no producer checkout
or private Inspector source is required after project creation.

Install C++20, CMake 3.21+, Ninja, Node/npm and Python 3.10+. Install the matching
SDK prefix with core, encoded_server and batch_server. Prepare matching local
telemetry-sdk/telemetry-ux npm tarballs with `npm pack --ignore-scripts`.
If paths were supplied when creating the project, run `python -B prepare.py`.
Otherwise run:

```
python -B prepare.py --sdk-prefix /installed/sdk --sdk-package /packages/telemetry-sdk-1.6.0.tgz --ux-package /packages/telemetry-ux-1.16.0.tgz
```

Pass --cmake, --ninja, --cxx, --node or --npm-cli to prepare.py if tools are not
on PATH. The page discovers the device through its Descriptor and needs no
generator. By default preparation writes
to a fresh sibling `<project-directory>-prepared`; your application sources are
separate from native builds and installed runtime packages.

For deployable browser files add --export-web files, or --export-web cpp for the
same files plus a C++17 Flash asset table. Output is <prepared>/www/ with a
MIME/length/SHA-256 manifest; pass --web-max-bytes and --web-max-files to enforce
your target's runtime budgets. The export needs no generated SDK. All
exporter code is included in this project; no producer checkout is needed.
Add --web-asset hints/presentation.json for each extra file under
examples/web_device_starter/. Names are source-relative, stay the same in www/,
and must be plain local paths; no file is loaded or applied automatically.

Create an external Python environment with websockets==15.0.1, then use its Python
to run `python -B serve.py`. On Windows its interpreter is Scripts/python.exe;
on Linux bin/python. Open http://127.0.0.1:8080 and press Connect. Read Config,
enable changes, Edit periodMs to 1 and Apply + readback: the Model normalizes it
to 10. Command Reset and Service Scale use the same Session/FIFO. Disconnect and
Reconnect are explicit and never replay an uncertain operation.

To run only the exported browser tree, use `python -B serve.py --exported` after
preparing with --export-web. This host test uses the same Model and Session;
the bundle itself needs no Python or Node on the serving device.

The server is a localhost reference HTTP/WebSocket host, not STM32 networking.
Its bootstrap routes, monotonically increasing exclusive session lease and
one-complete-TEQ1-frame-per-WS-message contract must be preserved when adapting
your own server. Socket closure alone does not establish remote retirement.
The reference supplies no production authentication/authorization policy.
'''
    files['project-options.json'] = encoded(options)
    files['README.md'] = ('# ' + name + '\n\n' + instructions + '''
This directory is application-owned. Regeneration is refused over an existing
directory; keep your edits here and generate a new directory to compare upgrades.
project-manifest.json records copied template hashes and the initial file hashes.
Do not place user code inside a code-generator-owned output directory.
''').encode('utf8')
    if len({relative.casefold() for relative in files}) != len(files):
        raise ValueError('Template destinations contain a case alias')
    manifest = {'format': 1, 'target': target, 'name': name,
                'templates': templates, 'files': {key: sha(value) for key, value in sorted(files.items())}}
    files['project-manifest.json'] = encoded(manifest)
    return files


# --- A program for one device (--target qt-device) -------------------------------------------------------

def program_name(device, plain=lambda text: ''):
    """The name of a program for a device of that name, which CMake, Qt and Windows take: Motor drive is MotorDrive."""
    words = re.findall('[A-Za-z0-9]+', device if device.isascii() else plain(device))
    name = ''.join(word[0].upper() + word[1:] for word in words)
    digits = re.match(r'\d*', name)[0]
    name = name[len(digits):][:40]
    name = name[0].upper() + name[1:] + digits[:8] if name else 'Device' + digits[:8] if digits else 'MyDevice'
    return name + 'Panel' if name.casefold() in {*TAKEN, *RESERVED} else name


def name_problem(name, proposed, plain):
    """Why a program cannot be called so, or None. proposed: what the device's own name gives."""
    if name.casefold() in TAKEN:
        return Refused('name-taken', '--name ' + name + ' is taken: CMake, Qt or Telemetry calls something of its own so',
                       name=name, by=TAKEN[name.casefold()], propose=program_name(name))
    why = ('empty' if not name else 'windows' if name.casefold() in RESERVED else 'digit' if name[0] in '0123456789'
           else 'letters' if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_-]*', name) else 'long' if len(name) > 64 else '')
    words = {'empty': 'is missing', 'windows': 'is the name of a device of Windows', 'digit': 'begins with a digit',
             'letters': 'has other than plain Latin letters, digits, - and _, or does not begin with a letter',
             'long': 'has more than 64 characters'}
    other = program_name(name, plain)
    other = proposed if other == 'MyDevice' else other
    return Refused('bad-name', '--name ' + name + ' ' * bool(name) + words[why], name=name, why=why, propose=other) if why else None


def first_there(path):
    while not path.exists() and path != path.parent:
        path = path.parent
    return path


def may_write(folder, folders_only=False):
    """Whether this person may make files and folders in a folder that is there, without making one; True when it cannot be told.
    folders_only: folders are enough, as for a new one with everything in it. Windows gives everybody that much on C:\\."""
    if os.name != 'nt':
        return os.access(folder, os.W_OK | os.X_OK)
    try:
        import ctypes
        from ctypes import wintypes
    except ImportError:
        return True
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
                                   wintypes.DWORD, wintypes.HANDLE)
    add_file, add_folder, share_all, open_existing, a_folder, denied = 0x2, 0x4, 0x7, 3, 0x02000000, 5
    # Opened with the right to add to it: Windows says yes or no, and nothing is added.
    handle = kernel.CreateFileW(str(folder), add_folder if folders_only else add_file | add_folder, share_all, None, open_existing, a_folder, None)
    if handle == wintypes.HANDLE(-1).value:
        return ctypes.get_last_error() != denied
    kernel.CloseHandle(wintypes.HANDLE(handle))
    return True


MANY = 1000


def occupied(folder):
    """What is known of a folder that is there: how many files, MANY for that many or more, and whether it is a program of ours."""
    if not folder.is_dir():
        return {'count': 1, 'program': False}
    count = 0
    for _, _, files in os.walk(folder):
        count += len(files)
        if count >= MANY:
            break
    lists = folder / 'CMakeLists.txt'
    ours = lists.is_file() and re.search(r'find_package\s*\(\s*Telemetry', lists.read_text(encoding='utf8', errors='replace'))
    return {'count': min(count, MANY), 'program': bool(ours)}


def free_name(folder):
    """A name beside it that nothing has: MotorDrive2."""
    base, number = folder.name.rstrip('0123456789') or folder.name, 2
    while (folder.parent / f'{base}{number}').exists():
        number += 1
    return f'{base}{number}'


def folder_problems(given, name_is_good):
    """(the folder as a path or None, what stands in its way)."""
    try:
        output = checked_path(given, as_there=True)
    except (ValueError, OSError) as error:
        return None, [Refused('refused', str(error))]
    problems = []
    try:
        plain_letters(output)
    except Refused as error:
        problems.append(error)
    # The folder is called as the program: while that name cannot stay, what has it does not matter.
    if name_is_good and output.exists() and not (output.is_dir() and not any(output.iterdir())):
        known = occupied(output)
        problems.append(Refused('folder-there', '--output must not exist or be empty; no existing file or directory is '
                                'overwritten: ' + str(output), folder=str(output), **known, propose=free_name(output)))
    if overlaps(output, checked_path(ROOT, exists=True)):
        problems.append(Refused('refused', '--output must be outside the creator checkout'))
    there = first_there(output)
    if not there.exists():
        problems.append(Refused('refused', 'There is no drive ' + str(there)))
    elif there.is_dir() and not may_write(there, folders_only=not output.exists()):
        problems.append(Refused('not-permitted', 'You may not create files in ' + str(there), folder=str(there)))
    return output, problems


def needed_versions(cmake):
    """What a project's CMakeLists.txt asks for."""
    found = {'Qt6': re.search(r'find_package\(Qt6 ([\d.]+)', cmake),
             'TelemetryUX': re.search(r'find_package\(TelemetryUX ([\d.]+)', cmake),
             'Telemetry': re.search(r'Telemetry_VERSION VERSION_LESS ([\d.]+)|find_package\(Telemetry ([\d.]+)', cmake)}
    return {name: next(filter(None, match.groups())) for name, match in found.items() if match}


def version_in(folder, library):
    """The version an installed package says it has; '' when it says none."""
    for file in (library + 'ConfigVersionImpl.cmake', library + 'ConfigVersion.cmake'):
        if (folder / file).is_file():
            found = re.search(r'set\(PACKAGE_VERSION "([\d.]+)"\)', (folder / file).read_text(encoding='utf8', errors='replace'))
            if found:
                return found[1]
    return ''


def older(found, needed):
    return tuple(map(int, found.split('.'))) < tuple(map(int, needed.split('.')))


INSTALL = 'Install it from this checkout: tools/install_packages.py ... --recording-and-serial --cobs-root cobs'


def libraries(args, needed, serial, output=None):
    """(the three folders or {}, what is known of them, everything that is missing)."""
    given = {key: getattr(args, key) for key in ('sdk_prefix', 'ux_prefix', 'qt_prefix') if getattr(args, key) is not None}
    if args.libraries is not None:
        if 'sdk_prefix' in given or 'ux_prefix' in given:
            return {}, {}, [Refused('refused', '--libraries stands for --sdk-prefix and --ux-prefix: give one or the other')]
        noted = {}
        try:
            noted = json.loads((args.libraries / 'installed.json').read_text(encoding='utf8'))
        except (OSError, ValueError):
            pass
        given = {'sdk_prefix': args.libraries / 'sdk', 'ux_prefix': args.libraries / 'ux',
                 'qt_prefix': args.qt_prefix or (Path(os.path.abspath(noted['qt'])) if isinstance(noted, dict) and noted.get('qt') else None)}
    elif given and len(given) != 3:
        return {}, {}, [Refused('refused', 'Supply all matching target paths together, or omit them all')]
    if not given:
        return {}, {}, []
    paths, known, problems = {}, {}, []
    if args.libraries is not None:
        known['folder'] = str(args.libraries)

    def look(key, library, find):
        if given[key] is None:
            problems.append(Refused('no-library', str(args.libraries) + ' does not say which Qt it was built with: give --qt-prefix',
                                    library='Qt6', folder=''))
            return None
        if not Path(given[key]).is_dir():
            problems.append(Refused('no-library', 'There is no folder ' + str(given[key]), library=library, folder=str(given[key])))
            return None
        try:
            path = checked_path(given[key], exists=True, as_there=True)
            if output is not None and overlaps(output, path):
                raise ValueError('--output must not overlap an installed prefix or package input')
            place = find(path)
        except (ValueError, OSError) as error:
            problems.append(error if isinstance(error, Refused) else Refused('refused', str(error)))
            return None
        paths[key] = str(path)
        version = version_in(place, library)
        if version:
            known[{'Telemetry': 'sdk', 'TelemetryUX': 'ux', 'Qt6': 'qt'}[library]] = version
        if version and library in needed and older(version, needed[library]):
            problems.append(Refused('library-older', library + ' ' + version + ' in ' + str(path) + ' is older than this one, which needs '
                                    + needed[library], library=library, folder=str(path), found=version, needed=needed[library]))
            return None
        return place

    look('sdk_prefix', 'Telemetry', lambda path: installed(path, 'Telemetry'))
    place = look('ux_prefix', 'TelemetryUX', lambda path: installed(path, 'TelemetryUX'))
    canvas = False
    if place:
        canvas = 'CanvasPainter' in (place / 'TelemetryUXConfig.cmake').read_text(encoding='utf8', errors='replace')
        known.update(serial=(place / 'TelemetryUXQmlSerialTargets.cmake').is_file(), canvasPainter=canvas)
        # telemetry_program(), without which no version of the library is new enough.
        if not (place / 'TelemetryProgram.cmake').is_file():
            problems.append(Refused('library-older', 'The Telemetry UX in ' + str(place) + ' is older than this one. ' + INSTALL,
                                    library='TelemetryUX', folder=str(place), found=known.get('ux', ''), needed=needed.get('TelemetryUX', '')))
        elif serial and not known['serial']:
            problems.append(Refused('library-without-serial', 'The Telemetry UX in ' + str(place)
                                    + ' was installed without the serial port. ' + INSTALL, folder=str(place)))
            serial = False
    place = look('qt_prefix', 'Qt6', installed_qt)
    if place:
        known['qtFolder'] = paths['qt_prefix']
        for module, wanted, what in (('Qt6CanvasPainter', canvas, 'Qt Canvas Painter'), ('Qt6SerialPort', serial, 'Qt Serial Port')):
            if wanted and not (place.parent / module / (module + 'Config.cmake')).is_file():
                problems.append(Refused('no-library', 'The Qt in ' + paths['qt_prefix'] + ' has no ' + what + '. Add it in the Qt installer',
                                        library=module, folder=paths['qt_prefix']))
    return paths, known, problems


def codegen(sdk):
    """telemetry_codegen, which reads a description: beside this file, in the installed SDK, or in a checkout beside this one."""
    places = [ROOT / 'tools', *([Path(sdk) / 'share/telemetry/tools'] if sdk else []), ROOT.parent / 'telemetry-sdk/tools']
    for place in places:
        if (place / 'telemetry_codegen/schema.py').is_file():
            return place / 'telemetry_codegen'
    raise Refused('no-library', 'No telemetry_codegen of the Telemetry SDK, which reads a device\'s description, in '
                  + ', '.join(map(str, places)), library='telemetry_codegen', folder='')


def template_file(relative, limit=1024 * 1024):
    source = checked_path(ROOT / relative, exists=True)
    if not source.is_file() or source.stat().st_size > limit:
        raise ValueError('Template is not a bounded ordinary file: ' + relative)
    return source.read_bytes()


class DeviceProject:
    """One project: everything that is known before the first file is written, and every reason not to write it."""

    def __init__(self, args):
        self.args, self.problems, self.device, self.look = args, [], None, None
        # Without a word about the device it is the template, as it stands.
        self.chosen = any(getattr(args, name) not in (None, False) for name in DEVICE_OPTIONS)
        ways = list(dict.fromkeys(args.connection or ('network', 'serial')))
        self.network, self.serial = 'network' in ways, 'serial' in ways
        # The program begins with the way that is known, and of two with the one named first.
        known = [way for way in ways if (args.serial_port if way == 'serial' else args.address or args.port)]
        self.first = (known or ways)[0]
        templates = {file: template_file('examples/qt_device/' + file) for file in QT_DEVICE}
        output = None
        name = args.name
        device_problem = None
        if self.chosen:
            try:
                self._describe()
            except Refused as error:
                device_problem = error
        plain = self.device.plain if self.device else lambda text: ''
        self.device_name = args.device_name or ('' if args.description else 'Thermostat')
        if self.device and args.description and not self.device_name:
            self.device_name = self.device.name_beside(args.description)
        proposed = program_name(self.device_name, plain)
        self.name = name = proposed if name is None else name
        problem = name_problem(name, proposed, plain)
        self.problems += [problem] if problem else []
        if args.output is not None:
            output, folder = folder_problems(args.output, problem is None)
            self.problems += folder
        self.output = output
        self.problems += [device_problem] if device_problem else []
        if self.look:
            self._count()
        needed = needed_versions(templates['CMakeLists.txt'].decode('utf8'))
        self.paths, self.libraries, missing = libraries(args, needed, self.serial, output)
        self.problems += missing
        self.examples = device_program.Examples(self.look) if self.look and args.examples else None
        self.files = self._files(templates, name if problem is None else proposed)
        self.problems = without_twins(self.problems)
        if output is not None and not missing and first_there(output).exists():
            there = first_there(output)
            free, need = shutil.disk_usage(there).free, sum(map(len, self.files.values()))
            if free < need:
                self.problems.append(Refused('disk-full', 'No room for the files on ' + (output.drive or str(there)),
                                             disk=output.drive or str(there), need=need, free=free))

    def _describe(self):
        args = self.args
        tool = codegen(args.sdk_prefix or (args.libraries / 'sdk' if args.libraries else None))
        file = args.description or ROOT / TRAINING
        try:
            data = file.read_bytes()
        except OSError as error:
            raise Refused('not-a-description', 'The device\'s description cannot be read: ' + str(error), file=str(file), why='unread') from None
        try:
            self.device = device_program.Device(data, tool)
        except device_program.NotOne as error:
            raise Refused('not-a-description', str(file) + ': ' + str(error), file=str(file), why=error.why) from None
        fields, curves = args.fields, args.plot
        if args.description is None and fields is None and args.list is None and curves is None:
            fields = TRAINING_FIELDS
        self.look = device_program.Look(self.device, fields or (), args.list or (), curves, bool(args.allow_writing))

    def _count(self):
        look = self.look
        if look.absent:
            self.problems.append(Refused('no-such-field', 'This device has no Field ' + ', '.join(look.absent), paths=look.absent))
        for option, count, most in (('--fields', len(look.placed), device_program.MOST_PLACES),
                                    ('--plot', len(look.curves), device_program.MOST_CURVES)):
            if count > most:
                self.problems.append(Refused('too-many-fields', f'{option}: {count} values, and {most} is the most', option=option,
                                             count=count, most=most))

    def _files(self, templates, name):
        if self.chosen and not self.look:
            return {}  # not known without the description
        files, module, args = dict(templates), uri(name), self.args
        texts = {file: templates[file].decode('utf8').replace('\r\n', '\n') for file in QT_DEVICE}
        texts['CMakeLists.txt'] = device_program.replaced(
            texts['CMakeLists.txt'], ('project(Thermostat ', 'project(' + name + ' ', 1), ('URI Thermostat\n', 'URI ' + module + '\n', 1),
            ('(thermostat', '(' + name.lower(), 4), where='CMakeLists.txt')
        texts['main.cpp'] = device_program.replaced(
            texts['main.cpp'], ('setApplicationName("Thermostat")', 'setApplicationName("' + name + '")', 1),
            ('showWindow(engine, "Thermostat", ', 'showWindow(engine, "' + module + '", ', 1), where='main.cpp')
        changed = ['CMakeLists.txt', 'main.cpp']
        if self.look:
            heating, header = texts['Heating.cpp'], texts['Heating.hpp']
            for file in ('Heating.cpp', 'Heating.hpp', 'Rules.js'):
                del files[file]
            examples = self.examples or None
            texts['CMakeLists.txt'] = device_program.cmake(texts['CMakeLists.txt'], serial=self.serial, examples=examples)
            texts['Device.qml'] = device_program.connection(
                texts['Device.qml'], writing=bool(args.allow_writing), network=self.network, serial=self.serial, first=self.first,
                address=args.address, port=args.port, serial_port=args.serial_port, baud=args.baud)
            texts['Main.qml'] = device_program.window(
                self.look, texts['Main.qml'], name=self.device_name if args.description else 'the training thermostat',
                serial=self.serial, network=self.network, examples=examples)
            changed += ['Device.qml', 'Main.qml']
            if examples:
                texts.update({'Calculation.cpp': examples.cpp(heating), 'Calculation.hpp': examples.hpp(header), 'Rules.js': examples.script()})
                changed += device_program.Examples.files
            if args.only_this_firmware:
                files['device/descriptor.bin'] = self.device.data
        for file in changed:
            files[file] = texts[file].encode('utf8')
        if len(self.paths) == 3:
            files['CMakeUserPresets.json'] = user_presets(name, self.paths)
        # The files a person reads, and no other: git keeps their history.
        return files

    def command(self):
        """The same by hand: what this script is started with."""
        args, words = self.args, ['create_project.py', '--target', 'qt-device', '--name', self.name]
        words += ['--output', str(self.output)] if self.output else []
        for name in ('libraries', 'sdk_prefix', 'ux_prefix', 'qt_prefix', 'description', 'device_name', 'fields', 'list', 'plot',
                     'allow_writing', 'connection', 'address', 'port', 'serial_port', 'baud', 'only_this_firmware', 'examples'):
            value = getattr(args, name)
            if value is None or value is False:
                continue
            words.append('--' + name.replace('_', '-'))
            words += [] if value is True else list(map(str, value)) if isinstance(value, (list, tuple)) else [str(value)]
        return words

    def facts(self):
        facts = {'target': 'qt-device', 'name': self.name}
        if self.output:
            facts['folder'] = str(self.output)
        facts['files'] = sorted(self.files)
        if self.look:
            facts.update(fields=[row.facts() for row in self.look.rows], **self.device.counted, inCpp=self.device.in_cpp(),
                         examples=bool(self.examples))
        if self.libraries:
            facts['libraries'] = self.libraries
        facts['command'] = self.command()
        return facts

    def words(self):
        """A plan for a person at the console."""
        lines = [self.name + (' in ' + str(self.output) if self.output else '') + ': ' + ', '.join(sorted(self.files))]
        for row in self.look.rows if self.look else ():
            facts = row.facts()
            limits = f' from {row.low} to {row.high}' if row.low is not None else ''
            what = {'nothing': 'not taken: ' + (f'{row.count} numbers' if row.why == 'array' else 'the device has no such Field'),
                    'line': 'a line in the list', 'curve': 'only on the plot'}.get(row.becomes, row.becomes)
            lines.append('  ' + row.path + ': ' + what + limits + (', in ' + row.unit if row.unit else '')
                         + (', on the plot' if facts.get('plot') and row.becomes != 'curve' else ''))
        if self.look:
            lines += [f'  {count} {word[:-1].capitalize()}{"s" * (count > 1)}: not taken' for word, count in self.device.counted.items() if count]
        return lines


DEVICE_OPTIONS = ('description', 'device_name', 'fields', 'list', 'plot', 'allow_writing', 'connection', 'address', 'port',
                  'serial_port', 'baud', 'only_this_firmware', 'examples')


def trouble(error, folder, need=0):
    """A failure of the disk as a refusal, with what could not be taken away again."""
    code, windows = getattr(error, 'errno', None), getattr(error, 'winerror', None)
    facts = {'folder': str(folder), 'left': getattr(error, 'left', [])}
    words = str(error) + ('. Left behind: ' + ', '.join(facts['left']) if facts['left'] else '. Nothing was left behind')
    if code in (errno.ENOSPC, getattr(errno, 'EDQUOT', errno.ENOSPC)) or windows in (39, 112):
        there = first_there(folder)
        return Refused('disk-full', words, disk=folder.drive or str(there), need=need, free=shutil.disk_usage(there).free, **facts)
    if isinstance(error, PermissionError) or code in (errno.EACCES, errno.EROFS):
        return Refused('not-permitted', words, **facts)
    return Refused('failed', words, reason=getattr(error, 'strerror', None) or str(error), **facts)


def write(path, data):
    with path.open('xb') as stream:
        stream.write(data)


def move(source, target):
    """To a name that nothing has. A scanner may hold a new file for a moment: Windows refuses until it lets go."""
    if target.exists():
        raise FileExistsError(errno.EEXIST, 'It has come to be there meanwhile', str(target))
    for wait in (0.05, 0.1, 0.2, 0.4, 0.8, None):
        try:
            return source.rename(target)
        except PermissionError:
            if os.name != 'nt' or wait is None:
                raise
            time.sleep(wait)


def place(output, files):
    """The whole folder or none of it: written beside, moved at the end. An empty folder that is there is taken, and
    stays when that fails; it may be all that this person may write, so the files are written inside it first. What
    could not be taken away again stands in the error's `left`."""
    parents, parent = [], output.parent
    while not parent.exists():
        parents.append(parent)
        parent = parent.parent
    beside, moved = (output if output.is_dir() else output.parent) / ('.' + output.name + '-' + secrets.token_hex(4)), []
    try:
        output.parent.mkdir(parents=True, exist_ok=True)
        beside.mkdir()
        for relative, data in sorted(files.items()):
            (beside / relative).parent.mkdir(exist_ok=True)
            write(beside / relative, data)
        if output.exists():
            for entry in sorted(beside.iterdir()):
                move(entry, output / entry.name)
                moved.append(output / entry.name)  # ours from here on: what somebody else put there is not taken away
            beside.rmdir()
        else:
            move(beside, output)
    except BaseException as error:
        mine = [path for path in (beside, *moved) if path.exists()]
        for path in mine:
            shutil.rmtree(path, ignore_errors=True) if path.is_dir() else path.unlink(missing_ok=True)
        for path in parents:
            try:
                path.rmdir()
            except OSError:
                pass
        error.left = [str(path) for path in (*mine, *parents) if path.exists()]
        raise


def without_twins(problems):
    """The same said of two folders is said once."""
    return list({(problem.state, str(problem)): problem for problem in problems}.values())


def in_the_way(problems):
    return [{'state': problem.state, **problem.facts, 'detail': str(problem)} for problem in problems]


def device_project(args, answer):
    project = DeviceProject(args)
    if args.plan:
        facts = {**project.facts(), 'problems': in_the_way(project.problems)}
        lines = project.words() + ['In the way:'] * bool(project.problems) + ['  ' + str(problem) for problem in project.problems]
        return answer('ready', '\n'.join(lines), **facts)
    if project.problems:
        first = project.problems[0]
        return answer(first.state, '\n'.join(map(str, project.problems)), **first.facts, problems=in_the_way(project.problems))
    try:
        place(project.output, project.files)
    except OSError as error:
        problem = trouble(error, project.output, sum(map(len, project.files.values())))
        return answer(problem.state, str(problem), **problem.facts, problems=in_the_way([problem]))
    words = 'Created qt-device project: ' + str(project.output) + '\n' + next_steps(project.output, project.name, project.paths)
    return answer('created', words, **project.facts())


def paths_into(args, answer):
    """--here: this computer's folders for a program that came without them, from git, say. No other file is touched."""
    problems, presets, facts, files = [], {}, {}, {}
    try:
        folder = checked_path(args.here, as_there=True)
    except (ValueError, OSError) as error:
        folder, problems = None, [Refused('refused', str(error))]
    if folder:
        facts['folder'] = str(folder)
        target, lists = folder / 'CMakeUserPresets.json', folder / 'CMakeLists.txt'
        if not lists.is_file():
            problems.append(Refused('not-a-program', str(folder) + ' is no Qt program: it has no CMakeLists.txt', folder=str(folder)))
        cmake = lists.read_text(encoding='utf8', errors='replace') if lists.is_file() else ''
        if target.exists():
            problems.append(Refused('already-there', str(target) + ' is there already, and stays as it is', folder=str(folder)))
        if not problems and not may_write(folder):
            problems.append(Refused('not-permitted', 'You may not create files in ' + str(folder), folder=str(folder)))
        options, known, missing = libraries(args, needed_versions(cmake), 'qml_serial' in cmake)
        if not options and not missing:
            missing = [Refused('refused', '--here needs --libraries, or the three folders')]
        problems = without_twins([*problems, *missing])
        try:
            presets = json.loads((folder / 'CMakePresets.json').read_text(encoding='utf8'))
        except FileNotFoundError:
            pass
        except (OSError, ValueError) as error:
            problems.append(Refused('refused', 'CMakePresets.json cannot be read: ' + str(error)))
        named = {each.get('name') for kind in ('configurePresets', 'buildPresets')
                 for each in (presets.get(kind, []) if isinstance(presets, dict) else [])}
        name = re.search(r'^\s*project\s*\(\s*([A-Za-z0-9_.+-]+)', cmake, re.M | re.I)
        preset = next(each for each in ('here', 'here-now', 'on-this-computer') if each not in named or each == 'on-this-computer')
        if len(options) == 3:
            files = {target.name: user_presets(name[1] if name else folder.name, options, preset, 'debug' not in named)}
        ignored = folder / '.gitignore'
        facts.update(files=sorted(files), preset=preset, libraries=known,
                     leftOutOfGit=ignored.is_file() and 'CMakeUserPresets.json' in ignored.read_text(encoding='utf8', errors='replace'))
    facts['command'] = ['create_project.py', '--here', str(folder or args.here)] + [
        word for key in ('libraries', 'sdk_prefix', 'ux_prefix', 'qt_prefix') if getattr(args, key) is not None
        for word in ('--' + key.replace('_', '-'), str(getattr(args, key)))]
    if args.plan:
        lines = ['CMakeUserPresets.json for ' + str(folder or args.here)] + ['In the way:'] * bool(problems) + ['  ' + str(each) for each in problems]
        return answer('ready', '\n'.join(lines), **facts, problems=in_the_way(problems))
    if problems:
        return answer(problems[0].state, '\n'.join(map(str, problems)), **problems[0].facts, problems=in_the_way(problems))
    beside = folder / (target.name + '-' + secrets.token_hex(4))
    try:
        write(beside, files[target.name])
        move(beside, target)
    except OSError as error:
        beside.unlink(missing_ok=True)
        error.left = [str(beside)] if beside.exists() else []
        problem = trouble(error, folder, len(files[target.name]))
        return answer(problem.state, str(problem), **problem.facts, problems=in_the_way([problem]))
    return answer('created', 'Created ' + str(target) + '. Next: cmake --preset ' + preset + ', or open CMakeLists.txt in Qt Creator', **facts)


class Options(argparse.ArgumentParser):
    """Its refusals are answers too where a program asked for data (--json)."""

    def error(self, message):
        if self.as_data:
            raise Refused('refused', message)
        super().error(message)


def main(argv=None):
    parser = Options(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--target', choices=(*QT_TARGETS, 'web-device'))
    parser.add_argument('--output', type=Path, help='the new folder')
    parser.add_argument('--name', help='the program; for qt-device without it what the name of the device gives')
    for option in ('sdk-prefix', 'ux-prefix', 'qt-prefix', 'sdk-package', 'ux-package'):
        parser.add_argument('--' + option, type=Path)
    parser.add_argument('--json', action='store_true', help='answer to a program: a state by name, its facts and the words')
    own = parser.add_argument_group('a program for a device of your own (qt-device; may still change)')
    own.add_argument('--libraries', type=Path, metavar='FOLDER',
                     help='what tools/install_packages.py made: the folder in the place of the three prefixes')
    own.add_argument('--plan', action='store_true', help='say what would be made and everything that stands in the way; write nothing')
    own.add_argument('--description', type=Path, metavar='FILE', help='the device\'s descriptor.bin; without it the training thermostat')
    own.add_argument('--device-name', metavar='NAME', help='what the device calls itself, which the file does not say')
    own.add_argument('--fields', nargs='*', metavar='PATH', help='these get a place of their own in the window, 12 at most')
    own.add_argument('--list', nargs='*', metavar='PATH', help='these get a line in a list beside the plot')
    own.add_argument('--plot', nargs='*', metavar='PATH',
                     help='these get a curve; without the option the numbers in the unit of the first')
    own.add_argument('--allow-writing', action='store_true', help='what can be written gets a slider, a list, a check box; else it only shows')
    own.add_argument('--connection', nargs='+', choices=('network', 'serial'), help='what the window offers; both without it')
    own.add_argument('--address', help='where the device is on the network')
    own.add_argument('--port', type=int)
    own.add_argument('--serial-port', help='COM6, /dev/ttyACM0')
    own.add_argument('--baud', type=int)
    own.add_argument('--only-this-firmware', action='store_true', help='the program refuses a device that describes itself otherwise')
    own.add_argument('--examples', action='store_true', help='a class in C++ and a script that use Fields of this device')
    own.add_argument('--here', type=Path, metavar='FOLDER',
                     help='no new program: CMakeUserPresets.json, the folders of this computer, for one that is there without it')
    parser.as_data = '--json' in (sys.argv[1:] if argv is None else argv)
    for stream in (sys.stdout, sys.stderr):
        # A unit may have a letter that the console does not.
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')

    def answer(state, words, **facts):
        # ASCII only, so no code page of a pipe can change it.
        print(json.dumps({'state': state, 'facts': facts, 'detail': words}, indent=2))
        return 0 if state == 'created' or state == 'ready' and not facts['problems'] else 1

    def said(state, words, **facts):
        """The same for a person."""
        if state not in ('created', 'ready'):
            print('Not made. ' + words, file=sys.stderr)
            return 2
        print(words)
        return 1 if facts.get('problems') else 0

    def needs(condition, message):
        if not condition:
            parser.error(message)

    try:
        args = parser.parse_args(argv)
        needs(args.target or args.here, 'the following arguments are required: --target')
        if args.target == 'qt-device' or args.here:
            # Where something is, a person says as it is seen from here: ../installed.
            for name in ('libraries', 'sdk_prefix', 'ux_prefix', 'qt_prefix', 'description', 'here'):
                if getattr(args, name) is not None:
                    setattr(args, name, Path(os.path.abspath(getattr(args, name))))
            needs(not (args.sdk_package or args.ux_package), '--sdk-package and --ux-package do not apply to this target')
            ways = args.connection or ('network', 'serial')
            needs('network' in ways or not (args.address or args.port), '--address and --port are of --connection network')
            needs('serial' in ways or not (args.serial_port or args.baud), '--serial-port and --baud are of --connection serial')
            needs(args.port is None or 0 < args.port < 65536, '--port is a number from 1 to 65535')
            needs(args.baud is None or 0 < args.baud, '--baud is a number above zero')
            if not args.here:
                needs(args.plan or args.output, 'the following arguments are required: --output')
                needs(args.plan or args.name is not None or args.device_name, 'the following arguments are required: --name')
        else:
            missing = [option for option in ('output', 'name') if getattr(args, option) is None]
            needs(not missing, 'the following arguments are required: ' + ', '.join('--' + option for option in missing))
            for option in ('libraries', 'plan', *DEVICE_OPTIONS):
                needs(getattr(args, option) in (None, False), '--' + option.replace('_', '-') + ' does not apply to this target')
    except Refused as error:
        return answer(error.state, str(error))
    try:
        if args.here:
            return paths_into(args, answer if args.json else said)
        if args.target == 'qt-device':
            return device_project(args, answer if args.json else said)
        if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_-]{0,63}', args.name) or args.name.casefold() in RESERVED:
            raise Refused('bad-name', '--name must be a non-reserved ASCII identifier of 1..64 characters', name=args.name)
        output = checked_path(args.output)
        if output.exists():
            raise Refused('folder-there', '--output must not exist; no existing file or directory is overwritten',
                          folder=str(output))
        if args.target in QT_TARGETS:
            plain_letters(output)
        if overlaps(output, checked_path(ROOT, exists=True)):
            raise ValueError('--output must be outside the creator checkout')
        allowed = ('sdk_prefix', 'ux_prefix', 'qt_prefix') if args.target in QT_TARGETS else (
            'sdk_prefix', 'sdk_package', 'ux_package')
        options = {}
        for key in ('sdk_prefix', 'ux_prefix', 'qt_prefix', 'sdk_package', 'ux_package'):
            value = getattr(args, key)
            if value is None:
                continue
            if key not in allowed:
                raise ValueError('--' + key.replace('_', '-') + ' does not apply to this target')
            path = checked_path(value, exists=True)
            if overlaps(output, path):
                raise ValueError('--output must not overlap an installed prefix or package input')
            options[key] = str(path)
        if options and set(options) != set(allowed):
            raise ValueError('Supply all matching target paths together, or omit them all')
        if 'sdk_prefix' in options:
            installed(Path(options['sdk_prefix']), 'Telemetry')
        if 'ux_prefix' in options:
            installed(Path(options['ux_prefix']), 'TelemetryUX')
            installed_qt(Path(options['qt_prefix']))
        if 'sdk_package' in options:
            package(Path(options['sdk_package']), 'telemetry-sdk')
            package(Path(options['ux_package']), 'telemetry-ux')
        files = render(args.target, args.name, options)
        # All names, inputs and destination bytes have been checked before mkdir.
        output.mkdir(parents=True, exist_ok=False)
        for relative, data in sorted(files.items()):
            destination = output / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            with destination.open('xb') as stream:
                stream.write(data)
    except (ValueError, OSError, tarfile.TarError, json.JSONDecodeError) as error:
        if args.json:
            state = getattr(error, 'state', 'failed' if isinstance(error, OSError) else 'refused')
            return answer(state, str(error), **getattr(error, 'facts', {}))
        parser.error(str(error))
    words = 'Created ' + args.target + ' project: ' + str(output) + '\nStart with ' + str(output / 'README.md')
    if args.json:
        return answer('created', words, target=args.target, name=args.name, folder=str(output), files=sorted(files))
    print(words)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
