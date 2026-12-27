#!/usr/bin/env python3
"""The device's files of a TelemetrySession over installed packages: what is asked before a changed copy is replaced, what
is kept and where, and what a session says of it. MIT."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import Installed

with Installed(__doc__) as check:
    check.build('check', HERE)
    check.run_scenarios('check', 'telemetry_qml_files_check', 'Qml files', 60000, timeout=1500)
