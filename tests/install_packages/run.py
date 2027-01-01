#!/usr/bin/env python3
"""tools/install_packages.py without building anything: the options it hands to CMake
with and without --recording-and-serial, the refusal of that option without a COBS
checkout, and the sentence it prints when the SDK checkout is not the pinned revision. MIT.

    python3 -B tests/install_packages/run.py"""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('install_packages', ROOT / 'tools/install_packages.py')
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


def expect(condition, what):
    if not condition:
        raise SystemExit('FAILED: ' + what)
    print('ok  ' + what)


def main():
    sdk_default, ux_default = tool.plan(Path('sdk'), False, None)
    expect(sdk_default == ['-DTELEMETRY_COMPONENTS=device;qt_device_server;qt_connection'], 'default SDK components unchanged')
    expect(ux_default == ['-DTELEMETRY_UX_BUILD_QT_CONNECTION=ON'], 'default UX options unchanged')
    sdk_all, ux_all = tool.plan(Path('sdk'), True, Path('/x/cobs'))
    expect('qt_serial_transport' in sdk_all[0] and '-DCOBS_ROOT=/x/cobs' in sdk_all, 'serial needs qt_serial_transport and COBS_ROOT')
    expect('-DTELEMETRY_UX_BUILD_RECORDING=ON' in ux_all and '-DTELEMETRY_UX_BUILD_SERIAL=ON' in ux_all,
           'option turns recording and serial on')
    _, without = tool.plan(Path('sdk'), False, None, canvas_painter=False)
    noted = tool.installed(ROOT, Path('/qt/6.12.0/kit'), True, False)
    version = (ROOT / 'VERSION').read_text(encoding='ascii').strip()
    expect(noted == {'format': 1, 'sdk': version, 'ux': version, 'qt': Path(os.path.abspath('/qt/6.12.0/kit')).as_posix(), 'serial': True, 'recording': True, 'canvasPainter': False},
           'installed.json says the versions, the Qt kit and what is in it')
    typed = tool.installed(ROOT, Path('../Qt/6.12.0/kit').absolute(), True, True)['qt']
    expect(typed == Path(os.path.abspath('../Qt/6.12.0/kit')).as_posix(), 'the Qt kit as it is, whichever way it was typed: ' + typed)
    expect(without == [*ux_default, '-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF'], 'UX without Qt Canvas Painter when asked for')
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        refused = subprocess.run([sys.executable, '-I', str(ROOT / 'tools/install_packages.py'), '--qt', str(folder),
                                  '--output', str(folder / 'out'), '--recording-and-serial'],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding='utf8')
        expect(refused.returncode == 2 and '--cobs-root' in refused.stderr, 'serial without a COBS checkout is refused in words')
        made = folder / 'made'
        (made / 'sdk').mkdir(parents=True)
        (made / 'sdk/VERSION').write_bytes(b'1')
        (made / 'sdk/somebody else.txt').write_bytes(b'2')
        tool.seal(made, {'format': 1}, ['sdk/VERSION'])
        said = (made / 'installed.json').read_bytes()
        expect(json.loads(said) == {'format': 1} and json.loads((made / tool.FILES).read_text(encoding='utf8')) == {'format': 1, 'files': {
            'sdk/VERSION': hashlib.sha256(b'1').hexdigest(), 'installed.json': hashlib.sha256(said).hexdigest()}},
               'the list has what was put there with its SHA-256, and nothing that stands beside it')
        repo = folder / 'sdk'
        repo.mkdir()
        git = ['git', '-C', str(repo), '-c', 'user.name=t', '-c', 'user.email=t@t']
        subprocess.run(git + ['init', '-q'], check=True)
        subprocess.run(git + ['commit', '-q', '--allow-empty', '-m', 'x'], check=True)
        head = subprocess.run(git + ['rev-parse', 'HEAD'], stdout=subprocess.PIPE, encoding='utf8', check=True).stdout.strip()
        pinned = json.loads(tool.PIN.read_text(encoding='utf8'))['sdkRevision']
        expect(head != pinned and 'released with the SDK at ' + pinned[:7] in (tool.pin_warning(repo) or ''),
               'another revision is said, with the pinned one')
        original = tool.PIN
        pin = folder / 'pin.json'
        pin.write_text(json.dumps({'sdkRevision': head}), encoding='utf8')
        tool.PIN = pin
        expect(tool.pin_warning(repo) is None, 'the pinned revision is not warned about')
        tool.PIN = original
    print('install_packages check passed')


if __name__ == '__main__':
    main()
