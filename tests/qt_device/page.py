#!/usr/bin/env python3
"""doc/YourDeviceIn15Minutes.md as a newcomer follows it: its commands, read from
the page and run in their order in an empty directory; then the two programs; then
what the page tells to add - a value, a recording, a second device - each with the
page's own lines; on Windows the folder to give to others too. MIT.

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

    def run(line, cwd):
        began = time.monotonic()
        result = subprocess.run(line, shell=True, cwd=cwd, env=environment, encoding='utf8', errors='replace',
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
        # Qt says so of every Debug build.
        lines = [line for line in said.splitlines() if not line.startswith('qml: ') and 'QML debugging is enabled' not in line]
        if ended is not None or lines or (shown and not re.search(shown, said)):
            raise RuntimeError(f'{program.name} (ended: {ended}) did not say {shown} alone:\n{said}')

    try:
        # 1 and 2: every command of the page but the programs, as it stands.
        cwd, programs = work, []
        for line in ''.join(blocks(page, 'sh')).splitlines():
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
        def change(name, old, new):
            path = project / name
            text = path.read_text(encoding='utf8')
            if text.count(old) != 1:
                raise RuntimeError(f'{name} has no one place of {old!r}')
            path.write_text(text.replace(old, new), encoding='utf8')

        def after(name, line, text):
            change(name, line, line + text)

        def part(title):
            begun = page.index(title + '\n')
            return page[begun:page.find('\n#', begun + 1)]

        # The settings of the check are not the reader's own.
        change('main.cpp', 'setOrganizationName("Own")', 'setOrganizationName("Own page check")')
        # The panel that shows all the device has.
        after('Main.qml', '        Label { text: Rules.mood(temperature.value, limit.value) }\n', blocks(part('## 2. Your window, in five minutes'), 'qml')[0])
        run('cmake --build --preset here', project)
        window(program)
        field, label, automatic = blocks(part('### Make it yours'), 'qml')
        command = '    TelemetryCommand { id: restart; session: Device; path: "system/Restart" }\n'
        after('Main.qml', command, field + '    Timer { interval: 200; running: true; repeat: true; onTriggered: if (uptime.available)'
              ' console.log("uptime", uptime.text, uptime.unit, "missing", Device.missing.length) }\n')
        after('Main.qml', '        Label { text: temperature.text + " " + temperature.unit; font.pointSize: Type.heading * 2 }\n', label)
        after('Device.qml', '    reconnectInterval: 2000\n', automatic)
        run('cmake --build --preset here', project)
        device = subprocess.Popen([str(work / 'installed' / ('training-device' + SUFFIX)), '0'], env=environment, text=True,
                                  stdout=subprocess.PIPE)
        try:
            port = re.search(r'answers on 127\.0\.0\.1:(\d+)', device.stdout.readline())
            if not port:
                raise RuntimeError('The device does not say where it answers')
            # The port a person types into the bar.
            after('Device.qml', automatic, f'    port: {port[1]}\n')
            run('cmake --build --preset here', project)
            window(program, r'qml: uptime \d+(\.\d+)? s missing 0')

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
        finally:
            device.kill()
            device.wait()

        # The folder to give away, on a computer without Qt.
        if os.name == 'nt':
            for line in blocks(part('## Give the program to others'), 'bat')[0].splitlines():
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
