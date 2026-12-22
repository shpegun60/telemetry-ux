#!/usr/bin/env python3
"""Every element of a session through a connection's whole life, with handlers that
do the worst, over installed packages and a device in the test. MIT."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import Installed

with Installed(__doc__) as check:
    check.build('check', HERE)
    check.run_check('check', 'telemetry_qml_life_check', 'Qml life', 2000, timeout=1500)
