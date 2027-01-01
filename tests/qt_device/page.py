#!/usr/bin/env python3
"""doc/YourDeviceIn15Minutes.md as a newcomer follows it: its commands, read from
the page and run in their order in an empty directory; then the two programs; then
what the page tells to add - a value, a recording, a second device - each with the
page's own lines; the program made for only one firmware, refused by the next one and
taken on; on Windows the folder to give to others too. Then every way to
join the libraries to a project of one's own, over the files that Qt Creator's
wizards write (wizard/), and what the page tells to do by hand. MIT.

The libraries come from the archive of a release, which is made here of the commits (tools/make_archive.py),
unpacked and started as the page says, in folders with a space. The way with git is walked up to its build,
which is the same one. Only the clones come from --sdk, --ux and --cobs instead of GitHub, and the kit's
path from --qt."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time
import zipfile
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import make_archive

PAGE = ROOT / 'doc/YourDeviceIn15Minutes.md'
# Where the libraries are on the page.
LIBRARIES = 'C:/Telemetry'
KIT = '/path/to/Qt/6.12.0/kit'
REPOSITORY = 'https://github.com/shpegun60/'
PIN = ROOT / '.github/release-pair.json'
# No serial port of any computer: the page's own may be somebody's board.
NO_PORT = 'COM250' if os.name == 'nt' else '/dev/ttyNONE'
SUFFIX = '.exe' if os.name == 'nt' else ''


def blocks(text, language):
    return re.findall(r'^```' + language + r'\n(.*?)^```$', text, re.M | re.S)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--work', required=True, type=Path, help='a new directory outside the checkout')
    parser.add_argument('--sdk', required=True, type=Path, help='a telemetry-sdk checkout to clone')
    parser.add_argument('--cobs', required=True, type=Path, help='a cobs checkout to clone')
    parser.add_argument('--ux', type=Path, default=ROOT, help='a telemetry-ux checkout to clone (this one)')
    parser.add_argument('--qt', required=True, type=Path)
    args = parser.parse_args()
    work = args.work.resolve()
    if work.exists() or ROOT in work.parents:
        parser.error('--work must be a new directory outside the checkout')
    work.mkdir(parents=True)
    page = PAGE.read_text(encoding='utf8')
    # The page puts the SDK at the revision this UX pins: a pin moved without the page fails here.
    pinned = json.loads(PIN.read_text(encoding='utf8'))['sdkRevision']
    named = re.findall(r'^git -C telemetry-sdk checkout (\w+)$', page, re.M)
    if named != [pinned]:
        raise RuntimeError(f'The page checks out {named}, .github/release-pair.json pins {pinned}')
    libraries = work / 'my libraries'
    environment = dict(os.environ, QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1',
                       XDG_CONFIG_HOME=str(work / 'settings'), XDG_DATA_HOME=str(work / 'data'), LOCALAPPDATA=str(work / 'settings'))
    # A reader has set none: what is built has to find Qt by itself, and the page's own lines the libraries.
    environment.pop('LD_LIBRARY_PATH', None)
    environment.pop('CMAKE_PREFIX_PATH', None)
    # And Python writes beside its scripts what it likes.
    environment.pop('PYTHONDONTWRITEBYTECODE', None)
    bare = dict(environment)
    environment['PATH'] = str(args.qt.resolve() / 'bin') + os.pathsep + environment.get('PATH', '')
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = bare['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
        # What a computer without Qt has.
        bare['PATH'] = str(Path(os.environ['WINDIR']) / 'System32')
    report = {'passed': False, 'commands': []}

    def run(line, cwd, env=environment):
        began = time.monotonic()
        # The page's folder is this one, with a space in it.
        line = re.sub(re.escape(LIBRARIES) + r'(\S*)', lambda found: f'"{libraries.as_posix()}{found[1]}"', line)
        result = subprocess.run(line, shell=True, cwd=cwd, env=env, encoding='utf8', errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=2400)
        seconds = round(time.monotonic() - began)
        (work / f"{len(report['commands'])}.log").write_text(result.stdout, encoding='utf8')
        report['commands'].append({'line': line, 'returncode': result.returncode, 'seconds': seconds})
        print(f'{seconds:5} s  {line}', flush=True)
        if result.returncode:
            raise RuntimeError(f'{line}\n{result.stdout[-6000:]}')
        return result.stdout

    def window(program, shown=None, env=environment):
        """The program, until it says what is expected, or for some seconds; it may say nothing else."""
        with (work / 'window.log').open('w', encoding='utf8') as log:
            started = subprocess.Popen([str(program)], env=env, cwd=program.parent, stdout=log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + (30 if shown else 4)
                said = ''
                while time.monotonic() < deadline and not (shown and re.search(shown, said)):
                    if started.poll() is not None:
                        break
                    time.sleep(0.2)
                    said = (work / 'window.log').read_text(encoding='utf8', errors='replace')
                ended = started.poll()
            finally:
                started.kill()
                started.wait()
        # Qt says so of every Debug build, and of the platform without a desktop.
        lines = [line for line in said.splitlines() if not line.startswith(('qml: ', 'said: '))
                 and 'QML debugging is enabled' not in line and 'propagateSizeHints' not in line]
        if ended is not None or lines or (shown and not re.search(shown, said)):
            raise RuntimeError(f'{program.name} (ended: {ended}) did not say {shown} alone:\n{said}')

    def comes_back(program, shown, gone):
        """The program with a device that goes, and comes back after a while: nobody touches the program."""
        started, port = device(at[0])
        with (work / 'window.log').open('w', encoding='utf8') as log:
            running = subprocess.Popen([str(program)], env=environment, cwd=program.parent, stdout=log, stderr=subprocess.STDOUT)
            heard = 0
            try:
                for what, act in ((shown, 'stop'), (gone, 'start'), (shown, None)):
                    deadline, found = time.monotonic() + 40, None
                    while not found and time.monotonic() < deadline and running.poll() is None:
                        time.sleep(0.2)
                        said = (work / 'window.log').read_text(encoding='utf8', errors='replace')
                        found = re.search(what, said[heard:], re.M)
                    if not found:
                        raise RuntimeError(f'{program.name} did not say {what} when the device had to {act or "be back"}:\n{said[-1500:]}')
                    heard = len(said)
                    if act == 'stop':
                        started.kill()
                        started.wait()
                        # What was said while it went is of neither.
                        time.sleep(0.5)
                        heard = len((work / 'window.log').read_text(encoding='utf8', errors='replace'))
                    elif act == 'start':
                        started = device(port)[0]
            finally:
                running.kill()
                running.wait()
                started.kill()
                started.wait()
        print(f'{program.name}: the device went and came back', flush=True)

    def part(title):
        """What stands under a heading, to the next one."""
        begun = page.index('\n' + title + '\n') + 1
        following = re.search(r'^#{2,4} ', page[begun + len(title):], re.M)
        return page[begun:begun + len(title) + following.start() if following else None]

    def editor(folder):
        """change(name, old, new) and after(name, line, text) of a project's files, each in one place."""
        def change(name, old, new):
            path = folder / name
            text = path.read_text(encoding='utf8')
            if text.count(old) != 1:
                raise RuntimeError(f'{name} has no one place of {old!r}')
            path.write_text(text.replace(old, new), encoding='utf8')

        return change, lambda name, line, text: change(name, line, line + text)

    def device(port='0', *firmware):
        """The training device on a port of its own, and that port."""
        started = subprocess.Popen([str(libraries / ('training-device' + SUFFIX)), port, *firmware], env=environment, text=True,
                                   stdout=subprocess.PIPE)
        port = re.search(r'answers on 127\.0\.0\.1:(\d+)', started.stdout.readline())
        if not port:
            started.kill()
            raise RuntimeError('The device does not say where it answers')
        return started, port[1]

    def one_firmware(project, program, started, port):
        """"Any firmware, or only one", with the project made so far; the device that runs at its end."""
        def files():
            return {path.relative_to(project).as_posix(): path.read_bytes() for path in project.rglob('*')
                    if path.is_file() and not path.relative_to(project).parts[0].startswith('build') and path.name != 'room.sqlite'}

        def other(*firmware):
            started.kill()
            started.wait()
            return device(port, *firmware)[0]

        def built():
            """Both commands of the page, the second alone when the program saved the description itself."""
            return run(build, project)

        fetch, build = blocks(part('### For only this firmware'), 'sh')[0].splitlines()
        fetch = fetch.replace('--port 5577', '--port ' + port)
        change, after = editor(project)
        # The line that says what became of it; the button in the window calls the same.
        after('Main.qml', '    Heating { id: heating; session: Device }\n',
              '    Timer { interval: 200; running: true; repeat: true; onTriggered: if (Device.refused) console.log("refused", Device.problem, '
              'JSON.stringify(Device.changes.map(change => change.text)), "saved", JSON.stringify(Device.saveDescription()));'
              ' else if (limit.available) console.log("limit", limit.text, limit.unit) }\n')
        before = files()
        run(fetch, project)
        said = built()
        now = files()
        if 'Types of the device: thermostat' not in said or {name for name in now if now[name] != before.get(name)} != {'device/descriptor.bin'}:
            raise RuntimeError('The description alone does not make it a program for only one firmware')
        window(program, r'qml: limit [\d.]+ .C')
        # The class with the device as a class, as the page has it.
        names = (project / 'Heating.cpp').read_text(encoding='utf8')
        (project / 'Heating.cpp').write_text(blocks(part('### For only this firmware'), 'cpp')[0], encoding='utf8')
        built()
        window(program, r'qml: limit [\d.]+ .C')

        # The next firmware, by the page's line, refused with what the page's table says; then the button.
        text = part('### Another firmware comes')
        line, = blocks(text, 'sh')[0].splitlines()
        if line != './training-device 5577 next':
            raise RuntimeError('The page starts another next firmware: ' + line)
        started = other('next')
        rows = [[cell.strip() for cell in row.strip('|').split('|')] for row in re.findall(r'^\| room/.*\|$', text, re.M)]
        lines = [f'{path} ' + (f'is in {now} now, was in {was}' if what == 'Unit' else f'has the range {now} now, was {was}')
                 for path, what, was, now, _ in rows]
        window(program, r'qml: refused This program was built for another firmware\. Connected: Thermostat, firmware 2\.0 '
               + re.escape(json.dumps(lines, ensure_ascii=False, separators=(',', ':'))).replace('\u00b0', '.') + ' saved ""')
        said = built()
        warning = re.search(r'^Main\.qml:\d+: (warning: .+)$', text, re.M)[1]
        for name in ('Main.qml', 'Heating.cpp'):
            if not re.search(re.escape(name) + r':\d+: ' + re.escape(warning), said):
                raise RuntimeError(f'The build does not name the place in {name}: {warning}\n{said[-3000:]}')
        window(program, r'qml: limit 29\d(\.\d+)? K')
        # The old firmware is back, and the program is made for it again with the two commands.
        started = other()
        window(program, r'qml: refused .*firmware 1\.0 ')
        run(fetch, project)
        built()
        window(program, r'qml: limit [\d.]+ .C')
        # Back to any firmware: the folder away, the class by names.
        shutil.rmtree(project / 'device')
        (project / 'Heating.cpp').write_text(names, encoding='utf8')
        built()
        started = other('next')
        window(program, r'qml: limit 29\d(\.\d+)? K')
        return other()

    def two_firmwares(project, program, port):
        """The second device with a description of its own, by the page's table."""
        rows = re.findall(r'^\| `(device/[\w/]*descriptor\.bin)` \| `(\w+\.qml)`: `(types: "\w+")` \|$', part('## A second device'), re.M)
        if [row[1] for row in rows] != ['Device.qml', 'Hall.qml']:
            raise RuntimeError('The page no longer says which description is whose: ' + str(rows))
        tcp = blocks(part('## By hand, always'), 'sh')[0].splitlines()[0].replace('--port 5577', '--port ' + port)
        before = {file: (project / file).read_text(encoding='utf8') for _, file, _ in rows}
        for description, file, types in rows:
            run(tcp.replace('device/descriptor.bin', description), project)
            (project / file).write_text(before[file].replace('TelemetrySession {', 'TelemetrySession {\n    ' + types + '\n'), encoding='utf8')
        run('cmake --build --preset here', project)
        window(program, r'qml: limit [\d.]+ .C')
        shutil.rmtree(project / 'device')
        for file, text in before.items():
            (project / file).write_text(text, encoding='utf8')

    # A port of its own for the device that goes and comes: chosen by the system once, and free since.
    with socket.socket() as free:
        free.bind(('127.0.0.1', 0))
        at = [str(free.getsockname()[1])]

    def joined(port):
        """Each way of "Join it to a project of your own", by the page's lines alone."""
        # The kit is Qt Creator's to give; the libraries are the project's own lines, with this computer's folders in them.
        for each in (PAGE, *sorted((ROOT / 'doc').glob('*.md')), ROOT / 'README.md'):
            if re.search(r'\bsetx\b|\.profile\b', each.read_text(encoding='utf8')):
                raise RuntimeError(f'{each.name} sets a variable for the whole computer, over what other libraries have there')
        kit = f'-DCMAKE_PREFIX_PATH="{args.qt.resolve().as_posix()}"'

        def here(text):
            """The page's folders are these ones."""
            put = text.replace(LIBRARIES + '/', libraries.as_posix() + '/')
            if put == text:
                raise RuntimeError('The page no longer says where the libraries are:\n' + text)
            return put.replace('C:/Qt/6.12.0/mingw_64', args.qt.resolve().as_posix())

        def build(folder):
            run(f'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug {kit}', folder)
            run('cmake --build build', folder)

        def fresh(name, wizard):
            folder = work / name
            shutil.copytree(HERE / 'wizard' / wizard, folder)
            return folder

        text = part('### A new project from Qt Creator')
        find, link = blocks(text, 'cmake')
        style, = blocks(text, 'cpp')
        imported, elements, label, serial = blocks(text, 'qml')
        if 'there write `footer: ` before it' not in text:
            raise RuntimeError('The page no longer says where the value stands in the window of the wizard')
        elements += label.replace('Label {', 'footer: Label {', 1)
        address = next(line for line in elements.splitlines(True) if ' host: ' in line)
        speak = ('    Timer {\n        interval: 200; running: true; repeat: true\n        onTriggered: if (temperature.available || device.problem)'
                 '\n            console.log("shown", temperature.text, temperature.unit, device.problem)\n    }\n')

        def quick(name, libraries_line, styled=True):
            """The wizard's window with the page's lines in it."""
            folder = fresh(name, 'quick')
            change, after = editor(folder)
            after('CMakeLists.txt', 'find_package(Qt6 REQUIRED COMPONENTS Quick)\n', libraries_line)
            with (folder / 'CMakeLists.txt').open('a', encoding='utf8') as file:
                file.write(link)
            if styled:
                change('main.cpp', '    QQmlApplicationEngine engine;\n', style + '    QQmlApplicationEngine engine;\n')
                after('main.cpp', '#include <QQmlApplicationEngine>\n', '#include <QQuickStyle>\n')
            after('Main.qml', 'import QtQuick.Controls.Basic\n', imported)
            after('Main.qml', '    title: qsTr("Hello World")\n', elements.replace('port: 5577', 'port: ' + port) + speak)
            return folder

        shown = r'qml: shown \d\d(\.\d+)? \S{1,2}C'
        program = Path('build') / ('appMyWindow' + SUFFIX)
        folder = quick('MyWindow', here(find))
        build(folder)
        window(folder / program, shown)
        # The device goes, and is back after a while.
        change, after = editor(folder)
        change('Main.qml', 'port: ' + port, 'port: ' + at[0])
        run('cmake --build build', folder)
        comes_back(folder / program, shown + ' ?$', r'qml: shown .*(refused|closed)')
        change('Main.qml', 'port: ' + at[0], 'port: ' + port)
        # The same over a serial port.
        change('Main.qml', address.replace('port: 5577', 'port: ' + port), serial.replace('COM6', NO_PORT))
        after('Main.qml', imported, 'import Telemetry.Serial\n')
        build(folder)
        window(folder / program, r'qml: shown +There is no port ' + re.escape(NO_PORT) + r' now\.')

        # A project that is there already: C++17 said, a style of its own. Others build it too, so the folders
        # stand beside it and not in it.
        where, wanted = find.splitlines(True)
        folder = quick('Already', wanted, styled=False)
        change, after = editor(folder)
        after('CMakeLists.txt', 'set(CMAKE_CXX_STANDARD_REQUIRED ON)\n', 'set(CMAKE_CXX_STANDARD 17)\n')
        others = part('### A project that others build too')
        preset, = blocks(others, 'json')
        (folder / 'CMakeUserPresets.json').write_text(here(preset), encoding='utf8')
        for command in ('cmake --preset here', 'cmake --build --preset here'):
            if f'`{command}`' not in others:
                raise RuntimeError('The page no longer says how such a project is built: ' + command)
            run(command, folder)
        window(folder / program, shown)

        # The libraries inside the repository; nothing installed is in reach.
        text = part('### The libraries inside your repository')
        inside, = blocks(text, 'cmake')
        folder = quick('Inside', inside)
        run('git init --quiet', folder)
        for line in blocks(text, 'sh')[0].splitlines():
            for name, source in (('telemetry-sdk', args.sdk), ('telemetry-ux', args.ux), ('cobs', args.cobs)):
                line = line.replace('git submodule add ' + REPOSITORY + name + ' ',
                                    f'git -c protocol.file.allow=always submodule --quiet add "{source.resolve().as_posix()}" ')
            run(line, folder)
        revision = subprocess.run(['git', '-C', str(work / 'by hand/telemetry-sdk'), 'rev-parse', 'HEAD'], stdout=subprocess.PIPE,
                                  encoding='utf8', check=True).stdout.strip()
        run(f'git -C third-party/telemetry-sdk checkout --quiet {revision}', folder)
        build(folder)
        said = (work / f"{len(report['commands']) - 2}.log").read_text(encoding='utf8')
        # Of ours alone: Qt has warnings of its own when an add-on of its is not installed.
        warned = [each for each in re.split(r'(?=^CMake Warning)', said, flags=re.M)[1:]
                  if re.search(r'Telemetry(UX)?::|telemetry_', each.split('\n--', 1)[0])]
        if warned:
            raise RuntimeError('CMake warns of the libraries inside a program:\n' + warned[0][:3000])
        window(folder / program, shown)

        # C++ alone, in a window of Qt Widgets.
        text = part('### A program without QML')
        find, link = blocks(text, 'cmake')
        header, member, constructor, serial = blocks(text, 'cpp')
        folder = fresh('MyWidgets', 'widgets')
        change, after = editor(folder)
        after('CMakeLists.txt', 'find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)\n', here(find))
        with (folder / 'CMakeLists.txt').open('a', encoding='utf8') as file:
            file.write(link)
        after('mainwindow.h', '#include <QMainWindow>\n', header)
        after('mainwindow.h', '    Ui::MainWindow *ui;\n', member)
        after('mainwindow.cpp', '#include "ui_mainwindow.h"\n', '#include <QLabel>\n#include <QStatusBar>\n#include <QTimer>\n#include <cstdio>\n')
        after('mainwindow.cpp', '    ui->setupUi(this);\n', constructor.replace('5577', port))
        after('mainwindow.cpp', next(line for line in constructor.splitlines(True) if 'setText(' in line),
              '            std::fprintf(stderr, "said: %s\\n", qPrintable(temperature->text()));\n            std::fflush(stderr);\n')
        build(folder)
        program = Path('build') / ('MyWidgets' + SUFFIX)
        window(folder / program, r'said: \d\d\.\d\s')
        change('mainwindow.cpp', f'127.0.0.1", {port}', f'127.0.0.1", {at[0]}')
        run('cmake --build build', folder)
        comes_back(folder / program, r'^said: \d\d\.\d$', r'^said: not connected')
        change('mainwindow.cpp', f'127.0.0.1", {at[0]}', f'127.0.0.1", {port}')
        change('mainwindow.cpp', next(line for line in constructor.splitlines(True) if 'connectTcpReference' in line).replace('5577', port),
               serial.replace('COM6', NO_PORT))
        after('mainwindow.cpp', '#include <QLabel>\n', '#include <integration/qt/SerialTransport.hpp>\n')
        change('CMakeLists.txt', 'COMPONENTS qt_connection)', 'COMPONENTS qt_connection qt_serial_transport)')
        change('CMakeLists.txt', 'Telemetry::qt_connection)', 'Telemetry::qt_connection Telemetry::qt_serial_transport)')
        build(folder)
        window(folder / program, r'said: not connected')

        # By hand: the description over the network, and from a port that is not there; the client's code.
        tcp, serial, generate = blocks(part('## By hand, always'), 'sh')[0].splitlines()
        project = unpacked / 'Thermostat'
        run(tcp.replace('--port 5577', '--port ' + port), project)
        try:
            run(serial.replace('COM6', NO_PORT), project)
        except RuntimeError as refused:
            if NO_PORT not in str(refused).split('\n', 1)[1]:
                raise
        else:
            raise RuntimeError('A description came from a serial port that is not there')
        run(generate, project)
        if not (project / 'device/descriptor.bin').is_file() or not list((project / 'thermostat-client').rglob('*.hpp')):
            raise RuntimeError('The description or the code of the client is not where the page says')

    unpacked = work
    try:
        # 1: the archive, unpacked and started as the page says; it asks nothing where it is told.
        first = part('## 1. Install the libraries, once') + part('### The archive')
        own_sdk = subprocess.run(['git', '-C', str(args.sdk.resolve()), 'cat-file', '-e', pinned + '^{commit}']).returncode != 0
        if own_sdk:
            # A shallow or override checkout of the SDK does not hold the pin: the page's clone does.
            print('SDK checkout lacks the pinned revision; the one it has is taken', flush=True)
        archive = make_archive.main(['--sdk', str(args.sdk), '--cobs', str(args.cobs), '--output', str(work)] + ['--sdk-revision', 'HEAD'] * own_sdk)
        if f'`{archive.name}`' not in first:
            raise RuntimeError('The page names another archive than ' + archive.name)
        start = 'Install.bat' if os.name == 'nt' else 'sh install.sh'
        if f'`{start}`' not in first:
            raise RuntimeError('The page starts something else than ' + start)
        with zipfile.ZipFile(archive) as packed:
            packed.extractall(work / 'my downloads')
        unpacked, = (work / 'my downloads').iterdir()
        # Said with its folder: a terminal may be told not to look in the one it is in.
        started_by = ('.\\' if os.name == 'nt' else '') + f'{start} --to "{libraries}" --qt "{args.qt.resolve().as_posix()}"'
        run(started_by, unpacked)
        # The client of the same person finds them by this.
        noted = json.loads((work / 'settings/Telemetry/libraries.json').read_text(encoding='utf8'))
        if noted != {'format': 1, 'libraries': libraries.as_posix()}:
            raise RuntimeError('Where the libraries are is noted as ' + str(noted))

        # Its list has every file that was put there: what is not in it, it would take for somebody else's and never replace.
        listed = set(json.loads((libraries / 'installed-files.json').read_text(encoding='utf8'))['files']) | {'installed-files.json'}
        there = {path.relative_to(libraries).as_posix() for path in libraries.rglob('*') if not path.is_dir()}
        if listed != there:
            raise RuntimeError('installed-files.json and the folder differ: ' + ', '.join(sorted(listed ^ there)[:20]))

        # With git, by hand: each line, the last up to the build, which is the same one. It looks for cmake after
        # everything else that it is told, so without one it has taken all of that.
        by_hand = work / 'by hand'
        by_hand.mkdir()
        lines = blocks(part('### With git, by hand'), 'sh')[0].splitlines()
        for line in lines[:-1]:
            if own_sdk and line.startswith('git -C telemetry-sdk checkout '):
                continue
            for name, source in (('telemetry-sdk', args.sdk), ('telemetry-ux', args.ux), ('cobs', args.cobs)):
                line = re.sub('^git clone ' + re.escape(REPOSITORY + name) + '$',
                              lambda _: f'git clone --quiet "{source.resolve().as_posix()}" {name}', line)
            run(line, by_hand)
        last = lines[-1].replace('python ', f'"{sys.executable}" ', 1).replace(KIT, args.qt.resolve().as_posix()).replace(LIBRARIES, 'libraries')
        try:
            run(last, by_hand, dict(environment, PATH=''))
        except RuntimeError as refused:
            if 'cmake is not on PATH' not in str(refused):
                raise
        else:
            raise RuntimeError('The libraries were built without cmake')

        # 2: every command of the page but the programs, as it stands.
        cwd, programs = unpacked, []
        for line in ''.join(blocks(part('## 2. Your window, in five minutes'), 'sh')).splitlines():
            if line.startswith('./'):
                programs.append(line[2:])
            elif line.startswith('cd '):
                cwd = cwd / line[3:]
            else:
                run(line, cwd)
        if cwd == unpacked or programs != ['training-device', 'thermostat']:
            raise RuntimeError('The page no longer makes a project and runs its two programs: ' + str(programs))
        project = cwd
        program = project / 'build' / ('thermostat' + SUFFIX)
        window(program)

        # 3: the page's own lines, each where the page says.
        change, after = editor(project)
        # The settings of the check are not the reader's own.
        change('main.cpp', 'setOrganizationName("Own")', 'setOrganizationName("Own page check")')
        # The panel that shows all the device has.
        after('Main.qml', '        Label { text: Rules.mood(temperature.value, limit.value) }\n', blocks(part('## 2. Your window, in five minutes'), 'qml')[0])
        run('cmake --build --preset here', project)
        window(program)
        field, label, automatic = blocks(part('### Make it yours'), 'qml')
        command = '    TelemetryCommand { id: restart; session: Device; path: "system/Restart" }\n'
        after('Main.qml', command, field + '    Timer { interval: 200; running: true; repeat: true; onTriggered: if (uptime.available)'
              ' console.log("uptime", uptime.text, uptime.unit, "missing", Device.missing.length, Rules.started()) }\n')
        # A line of one's own from the script, which knows the connection as the window does.
        own, = re.findall(r'`(Device\.log\.add\("[^"]+"\))`', part('### What happened'))
        (project / 'Rules.js').write_text((project / 'Rules.js').read_text(encoding='utf8') + 'function started() { ' + own
                                          + '; return Device.log.lines.text().length > 0 ? "said" : "not said" }\n', encoding='utf8')
        after('Main.qml', 'Theme.textMuted // quiet: it is not read now\n        }\n', label)
        # The device's files, as the page has them and the program is made with.
        if blocks(part("### The device's files"), 'qml')[0] not in (project / 'Main.qml').read_text(encoding='utf8'):
            raise RuntimeError("The page and Main.qml have other lines for the device's files")
        # The alarm, and the button that counts it, in the place of the bar's line.
        shown, alarm, bar = blocks(part('### What happened'), 'qml')
        after('Main.qml', command, alarm)
        change('Main.qml', '        TelemetryConnectionBar { session: Device; Layout.fillWidth: true; links: [SerialLink {}] }\n', bar)
        after('Device.qml', '    reconnectInterval: 2000\n', automatic)
        run('cmake --build --preset here', project)
        started, port = device()
        try:
            # A program from the device's own values, by the page's lines, each as it stands.
            cwd = unpacked
            for line in blocks(part('### From your own device, at once'), 'sh')[0].splitlines():
                if line.startswith('cd '):
                    cwd = cwd / line[3:]
                    continue
                said = run(line.replace('--port 5577', '--port ' + port), cwd)
                if ' inspect ' in line and 'room/Limit' not in said:
                    raise RuntimeError('The names of the device are not shown:\n' + said)
                if ' inspect ' in line:
                    # As by somebody who leaves -B out: Python keeps something between the libraries then.
                    run(line.replace('python -B ', 'python '), cwd)
            of_device = (cwd / 'Main.qml').read_text(encoding='utf8')
            if 'of Thermostat;' not in of_device or 'id: limitSlider' not in of_device or 'port: ' + port not in (cwd / 'Device.qml').read_text(encoding='utf8'):
                raise RuntimeError('The program is not made for the device that was asked:\n' + of_device)
            window(cwd / 'build' / ('room' + SUFFIX))
            # From git it comes without this computer's folders; the page's line writes them, and it builds.
            presets = cwd / 'CMakeUserPresets.json'
            whole = presets.read_bytes()
            presets.unlink()
            run(blocks(part('## By hand, always'), 'sh')[1], cwd)
            if presets.read_bytes() != whole:
                raise RuntimeError('--here writes another CMakeUserPresets.json than the new project has')
            # The port a person types into the bar.
            after('Device.qml', automatic, f'    port: {port}\n')
            run('cmake --build --preset here', project)
            window(program, r'qml: uptime \d+(\.\d+)? s missing 0 said')
            started = one_firmware(project, program, started, port)

            # 4: a recording with its panel, and a second device, by the page's lines.
            recording = part('### What was recorded')
            find, link = blocks(recording, 'cmake')[0].splitlines()
            change('CMakeLists.txt', re.search(r'^find_package\(TelemetryUX .*$', (project / 'CMakeLists.txt').read_text(encoding='utf8'), re.M)[0], find)
            change('CMakeLists.txt', 'target_link_libraries(thermostat PRIVATE TelemetryUX::qml TelemetryUX::qml_serial)', link)
            imported, elements = blocks(recording, 'qml')[0].split('\n\n')
            after('Main.qml', 'import Telemetry.Serial\n', imported + '\n')
            after('Main.qml', command, elements.rstrip('\n') + '\n'
                  + '    Timer { interval: 200; running: true; repeat: true; onTriggered: if (recorder.recording && recorder.saved > 1)'
                    ' console.log("recorded", recorder.filePath) }\n')
            plot = next(line for line in (project / 'Main.qml').read_text(encoding='utf8').splitlines() if 'TelemetryPlot {' in line)
            after('Main.qml', plot + '\n', blocks(recording, 'qml')[1])
            pages = '        StackLayout {\n            currentIndex: pages.currentIndex\n'
            second = part('## A second device')
            change('CMakeLists.txt', 'telemetry_program(thermostat CONNECTION Device.qml)\n', blocks(second, 'cmake')[0])
            (project / 'Hall.qml').write_text('pragma Singleton\nimport Telemetry\nTelemetrySession {}\n', encoding='utf8')
            change('Main.qml', pages, blocks(second, 'qml')[0] + pages)
            run('cmake --build --preset here', project)
            window(program, r'qml: recorded .*room\.sqlite')
            two_firmwares(project, program, port)
            joined(port)
        finally:
            started.kill()
            started.wait()

        # Started once more, after all that was done with the libraries: they are whole, and nothing is built.
        if not list(libraries.rglob('*.pyc')):
            raise RuntimeError('Python has kept nothing in the libraries, so nothing is tried here')
        said = run(started_by, unpacked)
        if 'Nothing is built again.' not in ' '.join(said.split()):
            raise RuntimeError('Started again, the installer does not find its libraries whole:\n' + said)

        # The folder to give away, on a computer without Qt.
        if os.name == 'nt':
            for line in blocks(part('## Given to others'), 'bat')[0].splitlines():
                run(line, project)
            give = project / 'build-release/give'
            size = sum(path.stat().st_size for path in give.rglob('*') if path.is_file())
            report['give_mb'] = round(size / 1e6)
            print(f'The folder to give away: {size / 1e6:.0f} MB', flush=True)
            # The check shows nothing on the desktop; the folder has the plugin for a desktop alone.
            shutil.copy(args.qt.resolve() / 'plugins/platforms/qoffscreen.dll', give / 'platforms')
            window(give / 'thermostat.exe', env=bare)
        report['passed'] = True
    except BaseException as error:
        report['error'] = str(error)
        raise
    finally:
        (work / 'summary.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print('The page works as written: installed in '
          + str(next(each['seconds'] for each in report['commands'] if ' --to ' in each['line'])) + ' s')


if __name__ == '__main__':
    main()
