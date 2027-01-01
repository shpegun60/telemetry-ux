#!/usr/bin/env python3
"""Recordings over the installed package: exact values written and read back, a
writer that cannot keep up, a disk that fails, files that are not recordings. MIT."""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import SUFFIX, Installed

with Installed(__doc__, ('ux', 'qt')) as check:
    build = check.build('build', HERE)
    # It knows no device and no window: a program without them records too.
    for name in ('LocalPath.hpp', 'RecordingStore.hpp', 'RecordingHistory.hpp'):
        header = check.prefix['ux'] / 'include/Telemetry/Recording' / name
        names = re.findall(r'#include\s*<([^>]+)>', header.read_text(encoding='utf8'))
        if any(re.match(r'(client|integration|telemetry|QtQml|QtQuick|QtGui|Telemetry/UX)/', name) for name in names):
            raise RuntimeError(header.name + ' names the SDK or QML')
    for name in ('store', 'history', 'size', 'reader', 'table', 'ends'):
        work = check.out / ('run-' + name)
        work.mkdir()
        check.report[name] = check.run(name, [build / ('recording_' + name + SUFFIX)], cwd=work).strip().splitlines()[-1:]
print('Recording: store and history checks passed')
