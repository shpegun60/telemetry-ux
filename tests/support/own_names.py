"""The names that a person gives to devices are his own (Telemetry/device-names.json, <Telemetry/UX/DeviceNames.hpp>): every
runner imports this, and the programs it starts have a list of this run alone, which is not there at first. MIT."""
import os
from pathlib import Path
import re
import tempfile

_folder = tempfile.TemporaryDirectory(prefix='telemetry-names-', ignore_cleanup_errors=True)
LIST = Path(_folder.name) / 'device-names.json'
os.environ['TELEMETRY_DEVICE_NAMES'] = str(LIST)


def unguarded(tests, pattern='**/*.py'):
    """The scripts under tests that start programs and have the list of whoever runs them."""
    return [path.relative_to(tests).as_posix() for path in sorted(tests.glob(pattern))
            if re.search(r'\bsubprocess\b', text := path.read_text(encoding='utf8')) and path.name != 'own_names.py'
            and not re.search(r'^(?:import own_names|from installed import )', text, re.M)]
