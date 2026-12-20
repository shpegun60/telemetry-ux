#!/usr/bin/env python3
"""doc/YourDeviceIn15Minutes.md as a newcomer follows it: its commands, read from
the page and run in their order in an empty directory; then the two programs; then
the change the page proposes, which the window must show. MIT.

Only the clones come from --sdk and --ux instead of GitHub, and the kit's path
from --qt."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PAGE = ROOT / 'doc/YourDeviceIn15Minutes.md'
KIT = '/path/to/Qt/6.12.0/kit'
REPOSITORY = 'https://github.com/shpegun60/'
PIN = ROOT / '.github/release-pair.json'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--work', required=True, type=Path, help='a new directory outside the checkout')
    parser.add_argument('--sdk', required=True, type=Path, help='a telemetry-sdk checkout to clone')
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
    environment = dict(os.environ, QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1')
    environment['PATH'] = str(args.qt.resolve() / 'bin') + os.pathsep + environment.get('PATH', '')
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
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

    def both(project, shown):
        """The device, and beside it the window, which must print what is expected without a warning."""
        suffix = '.exe' if os.name == 'nt' else ''
        device = subprocess.Popen([str(project / 'build' / ('thermostat-device' + suffix)), '0'], env=environment,
                                  text=True, stdout=subprocess.PIPE)
        window = None
        try:
            port = re.search(r'answers on 127\.0\.0\.1:(\d+)', device.stdout.readline())
            if not port:
                raise RuntimeError('The device does not say where it answers')
            with (work / 'window.log').open('w', encoding='utf8') as log:
                window = subprocess.Popen([str(project / 'build' / ('thermostat-window' + suffix)), port[1]],
                                          env=environment, stdout=log, stderr=subprocess.STDOUT)
                deadline = time.monotonic() + 30
                said = ''
                while time.monotonic() < deadline and not re.search(shown, said):
                    if window.poll() is not None:
                        break
                    time.sleep(0.2)
                    said = (work / 'window.log').read_text(encoding='utf8', errors='replace')
            lines = [line for line in said.splitlines() if not line.startswith('qml: ')]
            if not re.search(shown, said) or lines:
                raise RuntimeError(f'The window did not say {shown} alone:\n{said}')
        finally:
            for program in (window, device):
                if program:
                    program.kill()
                    program.wait()

    try:
        # 1 and 2: every command of the page but the programs, as it stands.
        cwd, programs = work, []
        for block in re.findall(r'^```sh\n(.*?)^```$', page, re.M | re.S):
            for line in block.splitlines():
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
                    for name, source in (('telemetry-sdk', args.sdk), ('telemetry-ux', args.ux)):
                        line = line.replace('git clone ' + REPOSITORY + name,
                                            f'git clone --quiet "{source.resolve().as_posix()}" {name}')
                    run(line.replace(KIT, args.qt.resolve().as_posix()), cwd)
        if cwd == work or programs != ['thermostat-device', 'thermostat-window']:
            raise RuntimeError('The page no longer makes a project and runs its two programs: ' + str(programs))
        project = cwd

        # 3: both run. The window is the page's own; one line says what it shows.
        main_qml = project / 'Main.qml'
        original = main_qml.read_text(encoding='utf8')
        speak = '    Timer {{ interval: 200; running: true; repeat: true; onTriggered: if ({0}.available) console.log("{0}", {0}.text, {0}.unit) }}\n'

        def change(path, after, text):
            source = path.read_text(encoding='utf8')
            if source.count(after) != 1:
                raise RuntimeError(f'{path.name} has no one place after {after!r}')
            path.write_text(source.replace(after, after + text), encoding='utf8')

        session = '    TelemetryField { id: target; objectName: "target"; session: dev; path: "room/Settings.target" }\n'
        change(main_qml, session, speak.format('temperature'))
        run('cmake --build --preset local', project)
        # The degree sign as the console's own encoding has it.
        both(project, r'qml: temperature \d\d\.\d+ \S{1,2}C')
        main_qml.write_text(original, encoding='utf8')

        # Make it yours: the page's own lines, each where the page says.
        yours = page[page.index('## Make it yours'):page.index('## Then the board')]
        member, line, field, label = re.findall(r'^```\w+\n(.*?)^```$', yours, re.M | re.S)
        change(project / 'Device.hpp', '\tfloat uptime = 0;\n', member)
        change(project / 'Device.hpp',
               'telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\\u00b0C"),\n', line)
        change(main_qml, session, field + speak.format('humidity'))
        change(main_qml, '                font.pointSize: Type.heading * 2\n            }\n', label)
        run('cmake --build --preset local', project)
        both(project, r'qml: humidity 45 %')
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
