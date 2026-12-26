#!/usr/bin/env python3
"""doc/YourDeviceIn15Minutes.md as a newcomer follows it: its commands, read from
the page and run in their order in an empty directory; then the two programs; then
what the page tells to add - a value, a recording, a second device - each with the
page's own lines; on Windows the folder to give to others too. Then every way to
join the libraries to a project of one's own, over the files that Qt Creator's
wizards write (wizard/), and what the page tells to do by hand. MIT.

Only the clones come from --sdk, --ux and --cobs instead of GitHub, and the kit's
path from --qt."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PAGE = ROOT / 'doc/YourDeviceIn15Minutes.md'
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
    environment = dict(os.environ, QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1',
                       XDG_CONFIG_HOME=str(work / 'settings'), XDG_DATA_HOME=str(work / 'data'))
    # A reader has set none: what is built has to find Qt by itself.
    environment.pop('LD_LIBRARY_PATH', None)
    bare = dict(environment)
    environment['PATH'] = str(args.qt.resolve() / 'bin') + os.pathsep + environment.get('PATH', '')
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = bare['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
        # What a computer without Qt has.
        bare['PATH'] = str(Path(os.environ['WINDIR']) / 'System32')
    report = {'passed': False, 'commands': []}

    def run(line, cwd, env=environment):
        began = time.monotonic()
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

    def device():
        """The training device on a port of its own, and that port."""
        started = subprocess.Popen([str(work / 'installed' / ('training-device' + SUFFIX)), '0'], env=environment, text=True,
                                   stdout=subprocess.PIPE)
        port = re.search(r'answers on 127\.0\.0\.1:(\d+)', started.stdout.readline())
        if not port:
            started.kill()
            raise RuntimeError('The device does not say where it answers')
        return started, port[1]

    def joined(port):
        """Each way of "Join it to a project of your own", by the page's lines alone."""
        # As the page has it said once for the computer; Qt Creator gives the kit.
        libraries = dict(environment, CMAKE_PREFIX_PATH=os.pathsep.join(str(work / 'installed' / each) for each in ('sdk', 'ux')))
        if not re.search(r'^setx CMAKE_PREFIX_PATH ', page, re.M) or 'export CMAKE_PREFIX_PATH=' not in page:
            raise RuntimeError('The page no longer says how a computer is told where the libraries are')
        kit = f'-DCMAKE_PREFIX_PATH="{args.qt.resolve().as_posix()}"'

        def build(folder, env=libraries):
            run(f'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug {kit}', folder, env)
            run('cmake --build build', folder, env)

        def fresh(name, wizard):
            folder = work / name
            shutil.copytree(HERE / 'wizard' / wizard, folder)
            return folder

        text = part('### A new project from Qt Creator')
        find, link = blocks(text, 'cmake')
        style, = blocks(text, 'cpp')
        imported, elements, serial = blocks(text, 'qml')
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
        folder = quick('MyWindow', find)
        build(folder)
        window(folder / program, shown)
        # The same over a serial port.
        change, after = editor(folder)
        change('Main.qml', address.replace('port: 5577', 'port: ' + port), serial.replace('COM6', NO_PORT))
        after('Main.qml', imported, 'import Telemetry.Serial\n')
        build(folder)
        window(folder / program, r'qml: shown .*serial port')

        # A project that is there already: C++17 said, a style of its own.
        folder = quick('Already', find, styled=False)
        change, after = editor(folder)
        after('CMakeLists.txt', 'set(CMAKE_CXX_STANDARD_REQUIRED ON)\n', 'set(CMAKE_CXX_STANDARD 17)\n')
        build(folder)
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
        revision = subprocess.run(['git', '-C', str(work / 'telemetry-sdk'), 'rev-parse', 'HEAD'], stdout=subprocess.PIPE,
                                  encoding='utf8', check=True).stdout.strip()
        run(f'git -C third-party/telemetry-sdk checkout --quiet {revision}', folder)
        build(folder, environment)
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
        after('CMakeLists.txt', 'find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)\n', find)
        with (folder / 'CMakeLists.txt').open('a', encoding='utf8') as file:
            file.write(link)
        after('mainwindow.h', '#include <QMainWindow>\n', header)
        after('mainwindow.h', '    Ui::MainWindow *ui;\n', member)
        after('mainwindow.cpp', '#include "ui_mainwindow.h"\n', '#include <QLabel>\n#include <QTimer>\n#include <cstdio>\n')
        after('mainwindow.cpp', '    ui->setupUi(this);\n', constructor.replace('5577', port))
        after('mainwindow.cpp', next(line for line in constructor.splitlines(True) if 'setText(' in line),
              '            std::fprintf(stderr, "said: %s\\n", qPrintable(temperature->text()));\n')
        build(folder)
        program = Path('build') / ('MyWidgets' + SUFFIX)
        window(folder / program, r'said: \d\d\.\d\s')
        change('mainwindow.cpp', next(line for line in constructor.splitlines(True) if 'connectTcpReference' in line).replace('5577', port),
               serial.replace('COM6', NO_PORT))
        after('mainwindow.cpp', '#include <QLabel>\n', '#include <integration/qt/SerialTransport.hpp>\n')
        change('CMakeLists.txt', 'COMPONENTS qt_connection)', 'COMPONENTS qt_connection qt_serial_transport)')
        change('CMakeLists.txt', 'Telemetry::qt_connection)', 'Telemetry::qt_connection Telemetry::qt_serial_transport)')
        build(folder)
        window(folder / program, r'said: not connected')

        # By hand: the description over the network, and from a port that is not there; the client's code.
        tcp, serial, generate = blocks(part('## By hand, always'), 'sh')[0].splitlines()
        project = work / 'Thermostat'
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

    try:
        # 1 and 2: every command of the page but the programs, as it stands.
        cwd, programs = work, []
        for line in ''.join(blocks(part('## 1. Install the libraries, once') + part('## 2. Your window, in five minutes'), 'sh')).splitlines():
            if line.startswith('git -C telemetry-sdk checkout ') and subprocess.run(
                    ['git', '-C', str(args.sdk.resolve()), 'cat-file', '-e', line.split()[-1] + '^{commit}']).returncode:
                # A shallow or override checkout of the SDK does not hold the pin: the page's clone does.
                print('SDK checkout lacks the pinned revision; the checkout line is skipped', flush=True)
                continue
            if line.startswith('./'):
                programs.append(line[2:])
            elif line.startswith('cd '):
                cwd = cwd / line[3:]
            else:
                for name, source in (('telemetry-sdk', args.sdk), ('telemetry-ux', args.ux), ('cobs', args.cobs)):
                    line = re.sub('^git clone ' + re.escape(REPOSITORY + name) + '$',
                                  lambda _: f'git clone --quiet "{source.resolve().as_posix()}" {name}', line)
                run(line.replace(KIT, args.qt.resolve().as_posix()), cwd)
        if cwd == work or programs != ['training-device', 'thermostat']:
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
        # The alarm, and the button that counts it, in the place of the bar's line.
        shown, alarm, bar = blocks(part('### What happened'), 'qml')
        after('Main.qml', command, alarm)
        change('Main.qml', '        TelemetryConnectionBar { session: Device; Layout.fillWidth: true; links: [SerialLink {}] }\n', bar)
        after('Device.qml', '    reconnectInterval: 2000\n', automatic)
        run('cmake --build --preset here', project)
        started, port = device()
        try:
            # The port a person types into the bar.
            after('Device.qml', automatic, f'    port: {port}\n')
            run('cmake --build --preset here', project)
            window(program, r'qml: uptime \d+(\.\d+)? s missing 0 said')

            # 4: a recording, and a second device, by the page's lines.
            ready = part('## 4. What is ready')
            find, link = blocks(ready, 'cmake')[0].splitlines()
            change('CMakeLists.txt', re.search(r'^find_package\(TelemetryUX .*$', (project / 'CMakeLists.txt').read_text(encoding='utf8'), re.M)[0], find)
            change('CMakeLists.txt', 'target_link_libraries(thermostat PRIVATE TelemetryUX::qml TelemetryUX::qml_serial)', link)
            imported, elements = blocks(ready, 'qml')[0].split('\n\n')
            after('Main.qml', 'import Telemetry.Serial\n', imported + '\n')
            after('Main.qml', command, ''.join(line + '\n' for line in elements.splitlines() if 'Plot' not in line)
                  + '    Timer { interval: 200; running: true; repeat: true; onTriggered: if (recorder.recording && recorder.saved > 1)'
                    ' console.log("recorded", recorder.filePath) }\n')
            plot = next(line for line in (project / 'Main.qml').read_text(encoding='utf8').splitlines() if 'TelemetryPlot {' in line)
            after('Main.qml', plot + '\n', '    ' + next(line for line in elements.splitlines() if 'Plot' in line) + '\n')
            second = part('## A second device')
            change('CMakeLists.txt', 'telemetry_program(thermostat CONNECTION Device.qml)\n', blocks(second, 'cmake')[0])
            (project / 'Hall.qml').write_text('pragma Singleton\nimport Telemetry\nTelemetrySession {}\n', encoding='utf8')
            after('Main.qml', plot + '\n', blocks(second, 'qml')[0])
            run('cmake --build --preset here', project)
            window(program, r'qml: recorded .*room\.sqlite')
            joined(port)
        finally:
            started.kill()
            started.wait()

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
          + str(next(each['seconds'] for each in report['commands'] if 'install_packages' in each['line'])) + ' s')


if __name__ == '__main__':
    main()
