#!/usr/bin/env python3
"""The connection made in QML, over installed packages: the example builds as a
program of its own, and its window is driven over a device in the test. MIT."""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import ROOT, Installed

EXAMPLE = ROOT / 'examples/qml_session'

with Installed(__doc__) as check:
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
    # The arrays' pictures, and what sends an array to them.
    check.run_scenarios('check', 'telemetry_qml_array_panel', 'Array panel', 750)
    # Where Details' buttons, facts and columns stand, in every state (DE-3), and
    # what a refused number leaves.
    check.run_scenarios('check', 'telemetry_qml_details_places', 'Details places', 13000)
