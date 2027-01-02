#!/usr/bin/env python3
"""The connection made in QML, over installed packages: the example builds as a
program of its own, and its window is driven over a device in the test. MIT."""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import ROOT, Installed
from one_name import chained, outside
from own_names import LIST, unguarded

EXAMPLE = ROOT / 'examples/qml_session'
# Where the name that the device says is the right one.
SAYS = {
    'lib/qt_connection/Telemetry/UX/DeviceHere.cpp': [('.name = session.deviceName()', 'the one place')],
    'lib/qt_connection/Telemetry/UX/DeviceFileTransfers.cpp': [('session.deviceName().simplified()', "the device's folder is called as the device calls itself")],
    'lib/qml/Telemetry/TelemetrySession.cpp': [('return session_.deviceName();', 'TelemetrySession.deviceName'),
                                               ('described(session_.deviceName()', 'TelemetrySession.device: what the device says of itself')],
    'lib/dynamic_configurator/Telemetry/UX/DynamicConfiguratorProvider.cpp': [('"# device: %1"', "the provider's, which is told shownName")],
    'lib/qml/Telemetry/TelemetryConnectionBar.qml': [('name: bar.session.deviceName', "the device's own, kept with the address")],
}

with Installed(__doc__) as check:
    past = outside(ROOT, ['lib'], SAYS)
    if past:
        raise RuntimeError("A device's name is taken past deviceHere() and shownName:\n" + '\n'.join(past))
    if past := chained(ROOT, ['lib', 'examples']):
        raise RuntimeError('A name may have a %1 of its own, and the next .arg() goes there:\n' + '\n'.join(past))
    # No check has the list of names of whoever runs it: each runner sets another one before it starts anything.
    if open_to := unguarded(HERE.parent):
        raise RuntimeError('These start programs with the list of names of the person who runs them, and want `import own_names`:\n' + '\n'.join(open_to))
    if Path(check.environment['TELEMETRY_DEVICE_NAMES']) != LIST or LIST.exists():
        raise RuntimeError('The list of names of this run is not its own: ' + check.environment['TELEMETRY_DEVICE_NAMES'])
    for name, source in (('example', EXAMPLE), ('check', HERE)):
        build = check.build(name, source)
        if 'Qt6Sql' in (build / 'build.ninja').read_text(encoding='utf8'):
            raise RuntimeError(name + ' links SQL, and records nothing')
    # The example names the library once, and calls nothing of it from C++.
    program = (EXAMPLE / 'main.cpp').read_text(encoding='utf8')
    if re.search(r'#include\s*<(?:Telemetry|integration)/', program):
        raise RuntimeError("The example's main.cpp includes the library: the connection is QML's")
    check.run_check('check', 'telemetry_qml_session_check', 'Qml session', 600)
    # The Watchlist behind others who fill the session's queue; it waits half a minute for its turn.
    check.run_check('check', 'telemetry_qml_session_check', 'Qml session crowded', 15, '--crowded')
    # What Details and the Batch keep and say when the link ends (DE-5). Most scenarios wait
    # for a break and the connection after it: one process is too slow for all of them under a sanitizer.
    check.run_scenarios('check', 'telemetry_qml_kept_details', 'Kept details', 490)
    # What was sent and not answered: in Problems until it is settled, and asked about before it goes again.
    check.run_check('check', 'telemetry_qml_unanswered', 'Unanswered', 100)
    # What the device wants a person asked about, before it is sent from a panel.
    check.run_check('check', 'telemetry_qml_asked', 'Asked', 550)
    # How many digits after the point the panels draw.
    check.run_check('check', 'telemetry_qml_decimals', 'Decimals', 120)
    # What a device is called, and the list of names that all programs of a person share.
    check.run_scenarios('check', 'telemetry_device_names', 'Device names', 700, timeout=400)
    # The arrays' pictures, and what sends an array to them.
    check.run_scenarios('check', 'telemetry_qml_array_panel', 'Array panel', 750)
    # Where Details' buttons, facts and columns stand, in every state (DE-3), and
    # what a refused number leaves.
    check.run_scenarios('check', 'telemetry_qml_details_places', 'Details places', 13000)
