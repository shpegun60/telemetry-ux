#!/usr/bin/env python3
"""The starter over installed packages: its device runs as a program, its window
is worked over TCP, and the page that explains it quotes its files. MIT."""
import json
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import ROOT, SUFFIX, Installed

EXAMPLE = ROOT / 'examples/qt_device'
PAGE = ROOT / 'doc/YourDeviceIn15Minutes.md'


def quoted():
    """Every block of the page under a file's name stands in that file."""
    page = PAGE.read_text(encoding='utf8')
    blocks = re.findall(r'^\[`([^`]+)`\]\(\.\./examples/qt_device/([^)]+)\):?\n\n```\w+\n(.*?)^```$', page, re.M | re.S)
    if {name for name, _, _ in blocks} != {'Device.hpp', 'device.cpp', 'Main.qml'}:
        raise RuntimeError('The page no longer quotes the files it explains: ' + str([name for name, _, _ in blocks]))
    pinned = json.loads((ROOT / '.github/release-pair.json').read_text(encoding='utf8'))['sdkRevision']
    named = re.findall(r'^git -C telemetry-sdk checkout (\w+)$', page, re.M)
    if named != [pinned]:
        raise RuntimeError(f'The page checks out {named}, .github/release-pair.json pins {pinned}')
    for name, target, text in blocks:
        if name != target or text.strip('\n') not in (EXAMPLE / name).read_text(encoding='utf8'):
            raise RuntimeError(f'The page says of {name} what is not in it:\n{text}')
    return len(blocks)


with Installed(__doc__) as check:
    check.report['quoted'] = quoted()
    for name, source in (('example', EXAMPLE), ('check', HERE)):
        check.build(name, source)
    # The device's file is a firmware's too, and the window learns the device when it connects.
    if re.search(r'#include\s*<(?:Qt|integration/)', (EXAMPLE / 'Device.hpp').read_text(encoding='utf8')):
        raise RuntimeError('Device.hpp knows of Qt or of a transport')
    if 'Device.hpp' in (EXAMPLE / 'window.cpp').read_text(encoding='utf8'):
        raise RuntimeError('The window includes the device')
    check.run_check('check', 'telemetry_qt_device_check', 'Qt device', 38, check.out / 'example' / ('thermostat-device' + SUFFIX))
