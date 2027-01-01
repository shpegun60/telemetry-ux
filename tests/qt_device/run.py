#!/usr/bin/env python3
"""The template of tools/create_project.py over installed packages: the training
device runs as a program, the window is worked over TCP, and the pages that explain
them quote their files. MIT."""
import json
from pathlib import Path
import re
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import ROOT, SUFFIX, Installed

EXAMPLE = ROOT / 'examples/qt_device'
DEVICE = ROOT / 'examples/training_device'
JOINED = ROOT / 'examples/into_your_program'
PAGE = ROOT / 'doc/YourDeviceIn15Minutes.md'
CODE = r'^```cpp\n(.*?)^```$'
OWN = '\n## One of your own on this computer\n'


def quoted():
    """Every block of the page under a file's name stands in that file."""
    page = PAGE.read_text(encoding='utf8')
    blocks = re.findall(r'^\[`([^`]+)`\]\(\.\./examples/qt_device/([^)]+)\):?\n\n```\w+\n(.*?)^```$', page, re.M | re.S)
    if {name for name, _, _ in blocks} != {'Main.qml', 'Heating.cpp', 'Rules.js'}:
        raise RuntimeError('The page no longer quotes the files it explains: ' + str([name for name, _, _ in blocks]))
    pinned = json.loads((ROOT / '.github/release-pair.json').read_text(encoding='utf8'))['sdkRevision']
    named = re.findall(r'^git -C telemetry-sdk checkout (\w+)$', page, re.M)
    if named != [pinned]:
        raise RuntimeError(f'The page checks out {named}, .github/release-pair.json pins {pinned}')
    for name, target, text in blocks:
        if name != target or text.strip('\n') not in (EXAMPLE / name).read_text(encoding='utf8'):
            raise RuntimeError(f'The page says of {name} what is not in it:\n{text}')
    # The version of UX a project asks for is the oldest that has all it uses, so that a release does not make a person's
    # libraries too old for nothing: one and the same in the template and on the page, and none that is still to come.
    # It is raised by hand, with the template that uses something newer. The section about the window for a recording
    # alone may ask for a newer one: that is what the window needs, and the rest does not.
    def asked(text):
        return {tuple(map(int, each.split('.'))) for each in
                re.findall(r'(?:TelemetryUX|Telemetry UX) (\d+\.\d+) (?:CONFIG|or newer)', text)}

    version = tuple(map(int, (ROOT / 'VERSION').read_text(encoding='ascii').split('.')[:2]))
    window = re.search(r'^### What was recorded\n.*?(?=^##)', page, re.M | re.S)[0]
    everywhere = asked(page.replace(window, '')) | asked((EXAMPLE / 'CMakeLists.txt').read_text(encoding='utf8'))
    there = asked(window)
    if len(everywhere) != 1 or len(there) != 1 or not max(everywhere) <= max(there) <= version:
        raise RuntimeError(f'A project asks for Telemetry UX {everywhere}, one with the window for a recording for {there}, VERSION is {version}')
    # What the build says of a value that is in another unit now names the line it stands in.
    line = int(re.search(r'^Main\.qml:(\d+): warning: room/Limit ', page, re.M)[1])
    if 'path: "room/Limit"' not in (EXAMPLE / 'Main.qml').read_text(encoding='utf8').splitlines()[line - 1]:
        raise RuntimeError(f'The page has a warning of Main.qml:{line}, and room/Limit stands elsewhere')
    # The lines that join the libraries to a program are the files', all of them, and stand on the page in their order.
    begun = page.index('### A new project from Qt Creator\n')
    for kind, names in (('quick', 'libraries.cmake link.cmake style.cpp import.qml device.qml label.qml serial.qml'),
                        ('widgets', 'libraries.cmake link.cmake include.hpp member.hpp device.cpp serial.cpp')):
        if {path.name for path in (JOINED / kind).iterdir()} != set(names.split()):
            raise RuntimeError(f'{JOINED / kind} has other files than the page shows')
        for name in names.split():
            language = {'.hpp': 'cpp'}.get(Path(name).suffix, Path(name).suffix[1:])
            text = '```' + language + '\n' + (JOINED / kind / name).read_text(encoding='utf8') + '```\n'
            if text not in page[begun:]:
                raise RuntimeError(f'The page does not show {kind}/{name} word for word, after the one before it')
            begun = page.index(text, begun) + len(text)
    device = (DEVICE / 'Device.hpp').read_text(encoding='utf8')
    written = re.findall(CODE, (DEVICE / 'README.md').read_text(encoding='utf8').split(OWN)[0], re.M | re.S)
    for text in written:
        if text.strip('\n') not in device:
            raise RuntimeError(f"The training device's README says what is not in Device.hpp:\n{text}")
    return len(blocks) + len(written)


def own(folder):
    """The training device with a value more, as its README says to make one of one's own."""
    page = (DEVICE / 'README.md').read_text(encoding='utf8')
    lines = re.findall(CODE, page.split(OWN)[1], re.M | re.S)
    if len(lines) != 2:
        raise RuntimeError(f"The training device's README adds a value in {len(lines)} lines, not in two")
    shutil.copytree(DEVICE, folder)
    device = (folder / 'Device.hpp').read_text(encoding='utf8')
    for place, line in zip(('struct Thermostat {\n', 'constexpr telemetry::Model model{\n    telemetry::group("room",\n'), lines):
        if device.count(place) != 1:
            raise RuntimeError(f'Device.hpp has no one place for {line.strip()}: {place}')
        device = device.replace(place, place + line)
    (folder / 'Device.hpp').write_text(device, encoding='utf8')
    return folder


with Installed(__doc__) as check:
    check.report['quoted'] = quoted()
    for name, source in (('device', DEVICE), ('example', EXAMPLE), ('check', HERE), ('own', own(check.out / 'own-source'))):
        check.build(name, source)
    # Configured without its preset, it says what is missing and what to write.
    flags = [flag for flag in check.flags if not flag.startswith('-DCMAKE_PREFIX_PATH=')]
    try:
        check.run('no-preset-configure', [check.cmake, '-S', EXAMPLE, '-B', check.out / 'no-preset', *flags,
                                          '-DCMAKE_PREFIX_PATH=' + str(check.prefix['qt'])])
    except RuntimeError as error:
        said = ' '.join(str(error).split())
        if not re.search(r'Telemetry UX [0-9.]+ or newer was not found', said) or 'cmake --preset here' not in said:
            raise
    else:
        raise RuntimeError('The template configures without Telemetry UX')
    # The device's file is a firmware's too.
    if re.search(r'#include\s*<(?:Qt|integration/)', (DEVICE / 'Device.hpp').read_text(encoding='utf8')):
        raise RuntimeError('Device.hpp knows of Qt or of a transport')
    check.run_check('check', 'telemetry_qt_device_check', 'Qt device', 70, check.out / 'device' / ('training-device' + SUFFIX))
    # The same window without `allowChanges: true`: whatever is pressed, the device is not changed.
    check.run_check('check', 'telemetry_qt_device_shows', 'Qt device', 10)
