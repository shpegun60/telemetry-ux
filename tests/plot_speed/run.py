#!/usr/bin/env python3
"""What the live Plot costs with Qt Canvas Painter and without it: 1, 4 and 16 curves, a reading every
10 and every 100 ms, a minute in view, two sizes. Run by hand; README.md says how to read it. MIT.

    python3 -B tests/plot_speed/run.py --build-dir /tmp/plot-speed --qt-prefix /path/to/qt            # no window
    python3 -B tests/plot_speed/run.py --build-dir /tmp/plot-speed --qt-prefix /path/to/qt --window   # on the screen

The build directory is kept and used again."""
import argparse
import itertools
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
import own_names

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILDS = {'card': ('with Qt Canvas Painter', 'ON'), 'processor': ('without it', 'OFF')}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build-dir', required=True, type=Path)
    parser.add_argument('--qt-prefix', required=True, type=Path)
    parser.add_argument('--window', action='store_true', help='draw in a window on the screen, and leave the computer alone meanwhile')
    parser.add_argument('--seconds', type=int, default=10, help='of each measurement')
    parser.add_argument('--curves', type=int, nargs='+', default=[1, 4, 16])
    parser.add_argument('--interval', type=int, nargs='+', default=[10, 100], help='ms between readings')
    parser.add_argument('--size', nargs='+', default=['1200x600', '2400x1200'])
    parser.add_argument('--cxx', default='g++')
    args = parser.parse_args()
    out, qt = args.build_dir.resolve(), args.qt_prefix.resolve()
    if ROOT == out or ROOT in out.parents:
        parser.error('--build-dir must be outside the sources')
    out.mkdir(parents=True, exist_ok=True)
    environment = dict(os.environ, QT_FORCE_STDERR_LOGGING='1')
    for name in ('QT_QUICK_BACKEND', 'QSG_RHI_BACKEND', 'QSG_RENDER_LOOP', 'QT_QPA_PLATFORM', 'QT_SCALE_FACTOR'):
        environment.pop(name, None)
    # A pixel is a pixel, whatever the screen is set to.
    environment['QT_ENABLE_HIGHDPI_SCALING'] = '0'
    if not args.window:
        # The real graphics card all the same, which Qt does not choose by itself without windows.
        environment.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='rhi')
        if os.name == 'nt':
            environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
    compiler = Path(shutil.which(args.cxx) or args.cxx).absolute()
    environment['PATH'] = os.pathsep.join((str(compiler.parent), str(qt / 'bin'), environment.get('PATH', '')))

    def call(what, command, seconds=3600):
        result = subprocess.run([str(part) for part in command], env=environment, encoding='utf8', errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=seconds)
        (out / (what + '.log')).write_text(result.stdout, encoding='utf8')
        if result.returncode:
            raise SystemExit(f'{what} failed:\n{result.stdout[-4000:]}')
        return result.stdout

    programs = {}
    for name, (_, option) in BUILDS.items():
        common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + str(compiler)]
        prefix = out / (name + '-ux')
        call(name + '-ux-configure', ['cmake', '-S', ROOT, '-B', out / (name + '-ux-build'), *common, '-DCMAKE_PREFIX_PATH=' + str(qt),
                                      '-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=' + option, '-DCMAKE_INSTALL_PREFIX=' + str(prefix)])
        call(name + '-ux-install', ['cmake', '--build', out / (name + '-ux-build'), '--target', 'install'])
        call(name + '-configure', ['cmake', '-S', HERE, '-B', out / name, *common, f'-DCMAKE_PREFIX_PATH={prefix};{qt}'])
        call(name + '-build', ['cmake', '--build', out / name])
        programs[name] = out / name / ('plot_speed.exe' if os.name == 'nt' else 'plot_speed')
    way = 'window' if args.window else 'offscreen'
    pictures = out / ('pictures-' + way)
    pictures.mkdir(exist_ok=True)
    rows = []
    for size, interval, curves, name in itertools.product(args.size, args.interval, args.curves, BUILDS):
        width, height = size.split('x')
        run = f'{name}-{size}-{interval}ms-{curves}'
        text = call(f'{way}-{run}', [programs[name], curves, interval, width, height, args.seconds, way, pictures / (run + '.png')],
                    args.seconds + 60)
        found = json.loads(text[text.index('{'):])
        if found['curvesByCard'] != (name == 'card'):
            raise SystemExit(f'{run}: the curves are drawn by the wrong one: {found}')
        rows.append({'build': name, **found})
        print(f"{size:>10} {interval:4d} ms {curves:3d} curves, {BUILDS[name][0]:<23}", json.dumps(found), flush=True)
    (out / f'{way}.json').write_text(json.dumps({'when': time.strftime('%Y-%m-%d %H:%M'), 'rows': rows}, indent=1) + '\n', encoding='utf8')
    (out / f'{way}.md').write_text(table(rows, args.window), encoding='utf8')
    print('\n' + table(rows, args.window))


def table(rows, window):
    """The figures side by side: with Qt Canvas Painter / without it."""
    three = lambda found: ' / '.join(f'{found.get(key, 0):.1f}' for key in ('median', 'p95', 'max'))
    one = lambda key: lambda row: f'{row[key]:.0f}'
    columns = ({'Frames a second': one('framesPerSecond'), 'Frames missed': one('missedFrames'),
                'The program stands still, ms a frame': lambda row: three(row['syncMs']),
                'A timer runs late, ms': lambda row: three(row['timerLateMs']), 'Processor, % of a core': one('processPercent')}
               if window else
               {'Frames a second': one('framesPerSecond'), 'Frames over 16.7 ms': one('lateFrames'),
                'A frame, ms': lambda row: three(row['frameMs']), 'of it the program stands still, ms': lambda row: three(row['syncMs']),
                'Processor for drawing, % of a core': one('drawingPercent')})
    lines = ['| Size | Readings | Curves | Curves drawn | ' + ' | '.join(columns) + ' |', '|---' * (4 + len(columns)) + '|']
    for row in rows:
        lines.append(f"| {row['width']} x {row['height']} | every {row['intervalMs']} ms | {row['curves']} | {BUILDS[row['build']][0]} | "
                     + ' | '.join(cell(row) for cell in columns.values()) + ' |')
    return '\n'.join(lines) + '\n\n(three figures: median, 95 of 100, the worst)\n'


if __name__ == '__main__':
    main()
