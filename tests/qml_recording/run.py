#!/usr/bin/env python3
"""A recorder and a plot of what it wrote, from QML, over installed packages and a
device in the test. MIT."""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from installed import ROOT, Installed

with Installed(__doc__) as check:
    check.build('check', HERE)
    # The page that has them all has every property they have.
    page = (ROOT / 'doc/QmlElements.md').read_text(encoding='utf8')
    said = set(re.findall(r'`(\w+)(?:\([^`]*\))?`', page))
    for types in sorted(p for p in check.prefix['ux'].rglob('*.qmltypes') if p.parent.name in ('Telemetry', 'Recording')):
        for part in types.read_text(encoding='utf8').split('Component {')[1:]:
            name = re.search(r'"Telemetry(?:\.Recording)?/(Telemetry\w+) 1\.0"', part)
            if not name or name[1] in ('TelemetryCall', 'TelemetryTraces', 'TelemetryCurve', 'TelemetryHistoryTraces'):
                continue
            missing = [each for each in re.findall(r'Property \{[^}]*?name: "(\w+)"', part, re.S) if each not in said]
            if missing or name[1] not in page:
                raise RuntimeError(f'doc/QmlElements.md says nothing of {name[1]}: {missing}')
    for element in sorted(p for p in check.prefix['ux'].rglob('Telemetry*.qml') if p.parent.name in ('Telemetry', 'Recording')):
        names = re.findall(r'^    (?:default |readonly |required )*property [\w<>.]+ (\w+)', element.read_text(encoding='utf8'), re.M)
        missing = [each for each in names if each not in said]
        if missing or element.stem not in page:
            raise RuntimeError(f'doc/QmlElements.md says nothing of {element.stem}: {missing}')
    check.run_check('check', 'telemetry_qml_recording_check', 'Qml recording', 96)
