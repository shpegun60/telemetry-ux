#!/usr/bin/env python3
"""A TelemetrySession over a serial port, from QML, over installed packages: a
device on a PTY where there are PTYs, a board where TELEMETRY_SERIAL_PORT names one.
MIT."""
from pathlib import Path
import os
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import Installed

with Installed(__doc__) as check:
    # The ports of a computer that is not there are put in the place of this one's by the SDK's sources;
    # the device on a PTY is the SDK's board protocol over its COBS profile.
    options = []
    if os.environ.get('TELEMETRY_SDK_SOURCE'):
        options = ['-DTELEMETRY_SDK_SOURCE=' + Path(os.environ['TELEMETRY_SDK_SOURCE']).as_posix()]
    pty = os.name != 'nt' and bool(options) and bool(os.environ.get('COBS_ROOT'))
    if pty:
        options += ['-DCOBS_ROOT=' + os.environ['COBS_ROOT']]
    check.build('check', HERE, *options)
    text = check.run_check('check', 'telemetry_qml_serial_check', 'Qml serial', 6, timeout=300)
    if pty and 'ports=0' in text:
        raise RuntimeError('No device was reached over a PTY')
