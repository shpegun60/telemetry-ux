#!/usr/bin/env python3
"""Real Qt window layout at desktop and minimum sizes, without network/device I/O. MIT."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inventory(root):
    return {p.relative_to(root).as_posix(): digest(p) for p in sorted(root.rglob('*'))
            if p.is_file() and '__pycache__' not in p.parts}


def sources():
    paths = [ROOT / 'VERSION', ROOT / 'tests/support/DynamicFixture.hpp', ROOT / 'lib/CMakeLists.txt',
             ROOT / 'lib/TelemetryUXConfig.cmake.in']
    for directory in (HERE, ROOT / 'tests/support', ROOT / 'lib'):
        paths += [p for p in directory.rglob('*') if p.is_file() and '__pycache__' not in p.parts]
    return {p.relative_to(ROOT).as_posix(): digest(p) for p in sorted(set(paths))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--sdk-prefix', type=Path, required=True)
    parser.add_argument('--qt-prefix', type=Path, required=True)
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--ninja', default='ninja')
    parser.add_argument('--jobs', type=int, default=2)
    args = parser.parse_args()
    output, sdk, qt = (p.resolve() for p in (args.build_dir, args.sdk_prefix, args.qt_prefix))
    if any(output == p or output in p.parents or p in output.parents for p in (ROOT, sdk, qt)):
        parser.error('output must be outside sources and installed dependencies')
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error('output must be new or empty; earlier evidence is never replaced')
    configs = list(sdk.rglob('TelemetryConfig.cmake'))
    if len(configs) != 1 or args.jobs < 1:
        parser.error('one installed SDK package and a positive job count are required')
    tools = {name: Path(shutil.which(getattr(args, name)) or getattr(args, name)).absolute()
             for name in ('cxx', 'cmake', 'ninja')}
    if not all(p.is_file() for p in tools.values()):
        parser.error('a required build executable is unavailable')
    output.mkdir(parents=True)
    environment = dict(os.environ, PYTHONDONTWRITEBYTECODE='1', QT_QPA_PLATFORM='offscreen',
                       QT_QUICK_BACKEND='software', QT_QUICK_CONTROLS_STYLE='Basic')
    for name in ('QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'LSAN_OPTIONS'):
        environment.pop(name, None)
    environment['PATH'] = os.pathsep.join((str(tools['cxx'].parent), str(qt / 'bin'), environment.get('PATH', '')))
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
    report = dict(passed=False, hardware=False, network=False, started_utc=datetime.now(timezone.utc).isoformat(),
                  commands=[], source_sha256_before=sources(), sdk_sha256_before=inventory(sdk),
                  tools={name: dict(path=str(path), sha256=digest(path)) for name, path in tools.items()})

    def run(name, command):
        command = list(map(str, command))
        result = subprocess.run(command, cwd=output, env=environment, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding='utf8', errors='replace', timeout=600)
        log = output / (name + '.log')
        log.write_text(result.stdout, encoding='utf8')
        report['commands'].append(dict(name=name, argv=command, exit=result.returncode, log=log.name, sha256=digest(log)))
        print(name + ': ' + str(result.returncode), flush=True)
        if result.returncode:
            raise RuntimeError(name + ' failed: ' + result.stdout[-6000:])
        return result.stdout

    try:
        run('configure', [tools['cmake'], '-S', HERE, '-B', output / 'build', '-G', 'Ninja',
            '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER='+str(tools['cxx']),
            '-DCMAKE_MAKE_PROGRAM='+str(tools['ninja']), '-DCMAKE_PREFIX_PATH='+str(qt),
            '-DTelemetry_DIR='+str(configs[0].parent), '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF',
            '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF', '-DCMAKE_CXX_FLAGS=-Wall -Wextra -Werror'])
        run('build', [tools['cmake'], '--build', output / 'build', '--parallel', args.jobs])
        binary = output / 'build' / ('telemetry_qml_layout_check.exe' if os.name == 'nt' else 'telemetry_qml_layout_check')
        report['executable'] = dict(sha256=digest(binary), bytes=binary.stat().st_size)
        text = run('runtime', [binary, output])
        match = re.search(r'QML layout checks=(\d+) warnings=0', text)
        if not match or int(match[1]) < 65:
            raise RuntimeError('missing successful geometry/warning contract')
        report['checks'] = int(match[1])
        search_binary = output / 'build' / ('telemetry_qml_search_providers.exe' if os.name == 'nt' else 'telemetry_qml_search_providers')
        search_text = run('search-providers', [search_binary])
        search_match = re.search(r'QML search native-provider checks=(\d+) warnings=0', search_text)
        if not search_match or int(search_match[1]) < 18:
            raise RuntimeError('missing native-provider search contract')
        report['search_providers'] = dict(checks=int(search_match[1]), executable_sha256=digest(search_binary))
        bulk_binary = output / 'build' / ('telemetry_qml_bulk_selection.exe' if os.name == 'nt' else 'telemetry_qml_bulk_selection')
        bulk_text = run('bulk-selection', [bulk_binary])
        bulk_match = re.search(r'QML bulk-selection checks=(\d+) warnings=0', bulk_text)
        if not bulk_match or int(bulk_match[1]) < 25:
            raise RuntimeError('missing bulk-selection UI contract')
        report['bulk_selection'] = dict(checks=int(bulk_match[1]), executable_sha256=digest(bulk_binary))
        typed_binary = output / 'build' / ('telemetry_qml_typed_watch.exe' if os.name == 'nt' else 'telemetry_qml_typed_watch')
        typed_text = run('typed-watch', [typed_binary, output])
        typed_match = re.search(r'Typed Watch checks=(\d+) warnings=0', typed_text)
        if not typed_match or int(typed_match[1]) < 45:
            raise RuntimeError('missing typed Watch explicit-commit and layout contract')
        report['typed_watch'] = dict(checks=int(typed_match[1]), executable_sha256=digest(typed_binary))
        actions_binary = output / 'build' / ('telemetry_qml_tree_actions.exe' if os.name == 'nt' else 'telemetry_qml_tree_actions')
        actions_text = run('tree-actions', [actions_binary])
        actions_match = re.search(r'QML tree-actions checks=(\d+) warnings=0', actions_text)
        if not actions_match or int(actions_match[1]) < 60:
            raise RuntimeError('missing tree-actions UI contract')
        report['tree_actions'] = dict(checks=int(actions_match[1]), executable_sha256=digest(actions_binary))
        theme_binary = output / 'build' / ('telemetry_qml_theme.exe' if os.name == 'nt' else 'telemetry_qml_theme')
        theme_text = run('theme', [theme_binary])
        theme_match = re.search(r'Theme checks=(\d+) warnings=0', theme_text)
        if not theme_match or int(theme_match[1]) < 9:
            raise RuntimeError('missing Theme and Type contract')
        report['theme'] = dict(checks=int(theme_match[1]), executable_sha256=digest(theme_binary))
        # The Watchlist's tree and row editor and the Batch's "+" row, built
        # since WL-2 and BA-1 but not run here until LP-1; and the live Plot.
        for name, binary_name, pattern, least in (
                ('watch-tree', 'telemetry_qml_watch_tree', r'Watch tree checks=(\d+) warnings=0', 230),
                # The Watchlist design of 20 November 2026 (WL-9, section H):
                # words and codes, the commit rules, held refused texts, write
                # feedback, one last-action line, the Name cap, the change mark.
                ('watch-look', 'telemetry_qml_watch_look', r'Watch look checks=(\d+) warnings=0', 300),
                ('batch-add', 'telemetry_qml_batch_add', r'Batch add checks=(\d+) warnings=0', 45),
                # UX-4a: the dialog over a test backend that derives from the facet alone.
                ('modbus-export', 'telemetry_qml_modbus_export', r'Modbus export checks=(\d+) warnings=0', 20),
                # UX-4b: the Device tree over a plain model and facets that derive from the contract alone.
                ('independent-tree', 'telemetry_qml_independent_tree', r'Independent tree checks=(\d+) warnings=0', 60),
                # UX-4c: Details over item models and facets that derive from the contracts alone.
                ('independent-details', 'telemetry_qml_independent_details', r'Independent details checks=(\d+) warnings=0', 40),
                # UX-4d: the Watchlist over a poller of the program's own - a plain model and a
                # facet that derives from WatchValues alone.
                ('independent-watch', 'telemetry_qml_independent_watch', r'Independent watch checks=(\d+) warnings=0', 50),
                # UX-4e: the Plot over a program's own samples (Q12) and the Batch over a list of its own.
                ('independent-plot', 'telemetry_qml_independent_plot', r'Independent plot checks=(\d+) warnings=0', 35),
                ('independent-batch', 'telemetry_qml_independent_batch', r'Independent batch checks=(\d+) warnings=0', 25),
                ('trace-plot', 'telemetry_qml_trace_plot', r'Trace plot checks=(\d+) warnings=0', 40),
                ('value-cell', 'telemetry_qml_value_cell', r'Value cell checks=(\d+) warnings=0', 60),
                ('details-tree', 'telemetry_qml_details_tree', r'Details tree checks=(\d+) warnings=0', 900),
                ('metadata-tree', 'telemetry_qml_metadata_tree', r'Metadata tree checks=(\d+) warnings=0', 40),
                ('undo-keys', 'telemetry_qml_undo_keys', r'Undo keys checks=(\d+) warnings=0', 60),
                # CO-1: columns the user arranges - the model, the store, Reset's undo.
                ('columns', 'telemetry_qml_columns', r'Columns checks=(\d+) warnings=0', 30),
                # The Details layout spec's checks 1-16 and the action feedback's
                # (Details and the Batch at the default body and at 125 %).
                ('details-layout', 'telemetry_qml_details_layout', r'Details layout checks=(\d+) warnings=0', 1300),
                # DF-1: the defaults under the table, over the real provider.
                ('details-defaults', 'telemetry_qml_details_defaults', r'Details defaults checks=(\d+) failures=0 warnings=0', 150),
                # The Device tree design's checks 1-14: kinds, types, guides,
                # keys, find in place and what survives a reconnect.
                ('device-tree-kinds', 'telemetry_qml_device_tree_kinds', r'Device tree kinds checks=(\d+) warnings=0', 900),
                # The designer's review of 20 November 2026 (section 14, part
                # A): the path grammar, groups inside groups, the indent step,
                # the context line, find by path and type, the path label.
                ('device-tree-groups', 'telemetry_qml_device_tree_groups', r'Device tree groups checks=(\d+) warnings=0', 150),
                # Part B (nested groups, scoped type names, the ceilings,
                # attributes skipped) and the tree's side of section 16.
                ('device-tree-named', 'telemetry_qml_device_tree_named', r'Device tree named checks=(\d+) warnings=0', 150),
                # WL-10b and DD-2: one add-by-path for the Watchlist, the
                # Batch and the Plot over PathCompletion, and a group that
                # brings everything to the Batch, through a real provider and
                # connection with a Batch.
                ('path-completion', 'telemetry_qml_path_completion', r'Path completion checks=(\d+) warnings=0', 190),
                # SC-1: a menu whose row goes while it is open leaves the window its shortcuts.
                ('row-menus', 'telemetry_qml_row_menus', r'Row menus checks=(\d+) warnings=0', 230),
                # LG-1: a line names its target and its outcome - a Command
                # run, a refused write, a Service, a grouped warning and its
                # resolution - severity by glyph, the source column at 360 px.
                ('log-lines', 'telemetry_qml_log_lines', r'Log lines checks=(\d+) warnings=0', 50),
                # VL-1: the device's range, unit and default in words - the
                # hint, the header, the refusal, a value outside the range.
                ('value-limits', 'telemetry_qml_value_limits', r'Value limits checks=(\d+) failures=0 warnings=0', 50)):
            binary = output / 'build' / (binary_name + ('.exe' if os.name == 'nt' else ''))
            found = re.search(pattern, run(name, [binary, output]))
            if not found or int(found[1]) < least:
                raise RuntimeError('missing ' + name + ' UI contract')
            report[name.replace('-', '_')] = dict(checks=int(found[1]), executable_sha256=digest(binary))
        report['screenshots'] = {p.name: digest(p) for p in sorted(output.glob('*.png'))}
        report['passed'] = True
    except Exception as error:
        report['error'] = str(error)
    finally:
        report['source_sha256_after'] = sources()
        report['sdk_sha256_after'] = inventory(sdk)
        if report['source_sha256_before'] != report['source_sha256_after'] or report['sdk_sha256_before'] != report['sdk_sha256_after']:
            report.update(passed=False, error='source or installed SDK changed during qualification')
        (output / 'summary.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf8')
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
