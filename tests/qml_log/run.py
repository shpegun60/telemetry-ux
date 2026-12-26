#!/usr/bin/env python3
"""The log and the problems of a program of one's own over installed packages: the models alone, a
session with a device, and the panels in windows. MIT."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import Installed

with Installed(__doc__) as check:
    check.build('check', HERE)
    check.run_check('check', 'telemetry_log_models_check', 'Log models', 1000)
    check.run_scenarios('check', 'telemetry_qml_log_check', 'Qml log', 120, timeout=180)
