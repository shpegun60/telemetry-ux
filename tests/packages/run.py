#!/usr/bin/env python3
"""The library by its layers: what each includes, and every configuration of the
package built, installed, found and used by a program over one component. MIT."""
import argparse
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
LIB = ROOT / 'lib'
SUFFIX = '.exe' if os.name == 'nt' else ''

# What a script may not call a thing of its own. The first are words of ECMAScript 3 and of the strict mode
# after it: the engine takes most of them, Qt Creator's editor does not and then understands nothing of the file.
OLD = ('abstract boolean byte char double final float goto int long native short synchronized throws transient volatile '
       'implements interface package private protected public static').split()
TODAY = ('await break case catch class const continue debugger default delete do else enum export extends false finally for '
         'function if import in instanceof let new null return super switch this throw true try typeof var void while with yield').split()
# Comments, strings and expressions between slashes: no words of the script.
QUIET = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|`(?:\\.|[^`\\])*`|'
                   r'(?:(?<=[(=,:!&|?\[])|(?<=return))\s*/(?:\\.|\[(?:\\.|[^\]\\\n])*\]|[^/\\\[\n])+/', re.S)

# The modules of Qt a layer may include, and the layers under it.
LAYERS = {
    'core': ({'QtCore'}, set()),
    'values': ({'QtCore'}, {'core'}),
    'reading': ({'QtCore'}, {'core', 'values'}),
    'recording': ({'QtCore', 'QtSql'}, set()),
}
ALL = ['core', 'values', 'reading', 'recording', 'configurator', 'dynamic_configurator', 'qt_connection', 'qml', 'qml_recording']
# What every configuration is asked for: a serial port needs an SDK with its serial
# transport, so none of these has it, and each says why.
ASKED = [*ALL, 'qml_serial']
PANELS = ['core', 'values', 'reading', 'configurator', 'dynamic_configurator', 'qt_connection', 'qml']
# Each from the options alone: with the SDK in reach or not, what the package has,
# what is there when a program names nothing.
CONFIGURATIONS = {
    'recording': (False, 'CONFIGURATOR=OFF RECORDING=ON', ['core', 'recording'], ['core', 'recording']),
    'view': (False, 'CONFIGURATOR=ON', ['core', 'configurator'], ['core', 'configurator']),
    'reading': (True, 'CONFIGURATOR=OFF READING=ON RECORDING=ON', ['core', 'values', 'reading', 'recording'],
                ['core', 'values', 'reading', 'recording']),
    'panels': (True, 'QT_CONNECTION=ON', PANELS, ['core', 'configurator']),
    'all': (True, 'QT_CONNECTION=ON RECORDING=ON', ALL, ['core', 'configurator']),
    # The view on a Qt that has no Qt Canvas Painter. Last: the tree compiles the panels anew for it.
    'processor': (False, 'CONFIGURATOR=ON CANVAS_PAINTER=OFF', ['core', 'configurator'], ['core', 'configurator']),
}
# The parts of Qt under the GPL or a bought licence alone (https://doc.qt.io/qt-6/licensing.html), by how their libraries begin.
GPL = ('CanvasPainter', 'Coap', 'Graphs', 'Grpc', 'HttpServer', 'Lottie', 'Bodymovin', 'Mqtt', 'NetworkAuth', 'Quick3D', 'QuickTimeline',
       'VirtualKeyboard', 'WaylandCompositor')
VIEW = {'Core', 'Gui', 'Network', 'OpenGL', 'Qml', 'Quick', 'QuickControls2'}
# The programs, the configuration each is built over, and all of Qt it may link.
PROGRAMS = {
    'core': ('recording', {'Core'}),
    'recording': ('recording', {'Core', 'Sql'}),
    'reading': ('reading', {'Core', 'Network'}),
    # A plot. Qt Canvas Painter (GPLv3 or commercial) comes with it, and brings Qt Widgets, unless the package is without.
    'plot': ('view', VIEW | {'CanvasPainter', 'Widgets'}),
    'plot-processor': ('processor', VIEW),
}


def layers():
    """A layer includes nothing of one above it, nor a module of Qt it does not name."""
    where = {path.relative_to(LIB / layer).as_posix(): layer for layer in LAYERS for path in (LIB / layer).rglob('*.hpp')}
    files = wrong = 0
    for layer, (modules, under) in LAYERS.items():
        for path in sorted((LIB / layer).rglob('*.[hc]pp')):
            files += 1
            for kind, name in re.findall(r'#\s*include\s*([<"])([^>"]+)[>"]', path.read_text(encoding='utf8')):
                if kind == '"':
                    good = (path.parent / name).is_file()
                elif re.match(r'Qt\w+/', name):
                    good = name.split('/')[0] in modules
                elif name.startswith('Telemetry/'):
                    good = where.get(name) in under | {layer}
                else:
                    good = not re.match(r'Q[A-Z]', name)
                if not good:
                    wrong += 1
                    print(f'{path.relative_to(ROOT).as_posix()}: {name} is not under {layer}')
    if wrong or files < 25:
        raise RuntimeError(f'{wrong} includes cross the layers, {files} files read')
    return files


def quoted():
    """A quoted include finds a file only from the including header's own directory, so it must
    lie there. Telemetry.UX quotes nothing: its directory is under no include root, a build tree
    reaches it through forwarding headers, and its files may move between topic directories."""
    wrong = []
    for path in sorted(LIB.rglob('*.hpp')):
        for name in re.findall(r'#\s*include\s*"([^"]+)"', path.read_text(encoding='utf8')):
            if LIB / 'qml/Telemetry/UX' in path.parents or not (path.parent / name).is_file():
                wrong.append(f'{path.relative_to(ROOT).as_posix()}: "{name}" must be <Telemetry/...>')
    if wrong:
        raise RuntimeError('a source-tree consumer may not find these includes:\n' + '\n'.join(wrong))


def words():
    """No reserved word is a name in the QML and the scripts of the library and the examples: none is given to
    a property, a signal, a function or an id, and of the old ones none is used but as a type, a member or a key."""
    given = re.compile(r'\b(?:property\s+[\w.]+(?:<[\w.]+>)?|signal|function|component|id\s*:)\s+(\w+)')
    used = re.compile(r'(\bproperty\s+|\bas\s+|[.:<]\s*)?\b(' + '|'.join(OLD) + r')\b(?!\s*:|\s+(?!(?:of|in|instanceof)\b)[A-Za-z_$])')
    names, wrong = 0, []
    for path in sorted(each for top in (LIB, ROOT / 'examples') for each in top.rglob('*') if each.suffix in ('.qml', '.js')):
        text = QUIET.sub(lambda quiet: '0' + '\n' * quiet[0].count('\n'), path.read_text(encoding='utf8'))
        found = [(each[1], each.start(1)) for each in given.finditer(text)]
        names += len(found)
        found = [each for each in found if each[0] in OLD + TODAY] + [(each[2], each.start(2)) for each in used.finditer(text) if not each[1]]
        first = {}
        for word, at in sorted(found, key=lambda each: each[1]):
            first.setdefault(word, text.count('\n', 0, at) + 1)
        wrong += [f'{path.relative_to(ROOT).as_posix()}:{line}: {word}' for word, line in first.items()]
    if wrong or names < 2000:
        raise RuntimeError(f'reserved words are names here, of {names} looked at:\n' + '\n'.join(wrong))
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('--build-dir', '--sdk-prefix', '--qt-prefix'):
        parser.add_argument(name, required=True, type=Path)
    # A build tree of the library to go through the configurations in: what it has
    # compiled already is not compiled again.
    parser.add_argument('--ux-build', type=Path)
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--ninja', default='ninja')
    args = parser.parse_args()
    out, sdk, qt = (p.resolve() for p in (args.build_dir, args.sdk_prefix, args.qt_prefix))
    if any(out == base or base in out.parents or out in base.parents for base in (ROOT, sdk, qt)):
        parser.error('--build-dir must be outside the sources and the installed prefixes')
    if out.exists() and any(out.iterdir()):
        parser.error('--build-dir must be new or empty')
    out.mkdir(parents=True, exist_ok=True)
    tree = args.ux_build.resolve() if args.ux_build else out / 'ux-build'
    cxx, cmake, ninja = (str(Path(shutil.which(tool) or tool).absolute()) for tool in (args.cxx, args.cmake, args.ninja))
    environment = dict(os.environ, QT_FORCE_STDERR_LOGGING='1', QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software')
    if os.name == 'nt':
        environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
    environment['PATH'] = os.pathsep.join((str(Path(cxx).parent), str(qt / 'bin'), environment.get('PATH', '')))
    report = {'passed': False, 'layers': 0, 'packages': {}, 'programs': {}}

    def run(name, command, env=environment):
        result = subprocess.run([str(part) for part in command], cwd=out, env=env, encoding='utf8', errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=3600)
        (out / (name + '.log')).write_text(result.stdout, encoding='utf8')
        print(f'{name}: {result.returncode}', flush=True)
        if result.returncode:
            raise RuntimeError(f'{name} failed:\n{result.stdout[-8000:]}')
        return result.stdout

    def flags(name, *prefixes):
        # Nothing remembered of the configuration before.
        return ['-U', 'Telemetry*_DIR', '-U', 'COMPONENTS', '-U', 'TELEMETRY_UX_BUILD_CANVAS_PAINTER',
                '-DCMAKE_DISABLE_FIND_PACKAGE_Qt6CanvasPainter=' + ('ON' if name == 'processor' else 'OFF'),
                '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + cxx,
                '-DCMAKE_MAKE_PROGRAM=' + ninja, '-DCMAKE_PREFIX_PATH=' + ';'.join(map(str, prefixes)),
                '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF']

    def given(name, program, package):
        """The modules of Qt a program takes along when it is given to others, and what it says when it runs so: on
        Windows from the folder windeployqt makes, with nothing else in reach; elsewhere what it loads."""
        plot = HERE.parent / 'qml_package/OwnPlot.qml'
        if os.name != 'nt':
            return set(re.findall(r'libQt6(\w+)\.so', run(name + '-loads', ['ldd', program]))), run(name + '-run', [program, plot])
        folder = out / 'given' / name
        folder.mkdir(parents=True)
        shutil.copyfile(program, folder / program.name)
        # Without the plugins for a debugger: one of them brings a part of Qt Quick 3D, which is under the GPL too.
        run(name + '-deploy', [qt / 'bin/windeployqt.exe', '--release', '--no-translations', '--compiler-runtime', '--skip-plugin-types', 'qmltooling',
                               '--qmldir', plot.parent, '--qmlimport', package / 'lib/qml', folder / program.name])
        # Only a check needs this one.
        shutil.copyfile(qt / 'plugins/platforms/qoffscreen.dll', folder / 'platforms/qoffscreen.dll')
        alone = dict(environment, PATH=str(Path(os.environ.get('SYSTEMROOT', r'C:\Windows')) / 'System32'))
        text = run(name + '-run', [folder / program.name, plot], alone)
        return {each.stem[3:] for each in folder.rglob('Qt6*.dll')}, text

    try:
        quoted()
        report['names'] = words()
        report['layers'] = layers()
        for name, (with_sdk, options, has, default) in CONFIGURATIONS.items():
            chosen = {**dict.fromkeys(('INSPECTOR', 'CONFIGURATOR', 'DYNAMIC_CONFIGURATOR', 'QT_CONNECTION', 'READING', 'RECORDING', 'SERIAL'), 'OFF'),
                      **dict(each.split('=') for each in options.split())}
            prefix = out / 'packages' / name
            under = (sdk, qt) if with_sdk else (qt,)
            run(name + '-configure', [cmake, '-S', ROOT, '-B', tree, *flags(name, *under), '-DCMAKE_INSTALL_PREFIX=' + str(prefix),
                                      *(f'-DTELEMETRY_UX_BUILD_{each}={value}' for each, value in chosen.items())])
            run(name + '-install', [cmake, '--build', tree, '--target', 'install', '--parallel', '2'])
            # Every component by its name: there, or why not.
            text = run(name + '-found', [cmake, '-S', HERE / 'found', '-B', out / 'found' / name, *flags(name, prefix, *under),
                                         '-DCOMPONENTS=' + ';'.join([*ASKED, 'nonsense'])])
            answers = {each: (found == 'TRUE', why) for each, found, why in re.findall(r'answer\|(\w+)\|(\w+)\|(.*)', text)}
            found = [each for each in ASKED if answers[each][0]]
            # One reason for what was asked, and of nothing else.
            unsaid = [each for each, (good, why) in answers.items() if not good and not re.fullmatch(each + r': [^:]+', why.strip())]
            if found != has or unsaid or 'no such component' not in answers['nonsense'][1]:
                raise RuntimeError(f'{name}: found {found}, not {has}; said nothing of {unsaid}')
            if f'default|{";".join(default)}' not in text.replace('\r', ''):
                raise RuntimeError(f'{name}: asked for none, not {default} is found:\n{text[-400:]}')
            # For tools: where the QML modules are, in this package and no other.
            modules = Path(re.search(r'modules\|(.*)', text)[1].strip())
            if 'configurator' in has and (prefix not in modules.parents or not (modules / 'Telemetry/UX/qmldir').is_file()):
                raise RuntimeError(f'{name}: its QML is not in {modules}')
            # Every file a module's qmldir names is in the package, for the tools that read it.
            absent = [f'{qmldir.parent.relative_to(modules).as_posix()}/{file}'
                      for qmldir in (sorted(modules.rglob('qmldir')) if prefix in modules.parents else [])
                      for file in re.findall(r'\s(\w+\.(?:qml|js))\s*$', qmldir.read_text(encoding='utf8'), re.M)
                      if not (qmldir.parent / file).is_file()]
            if absent:
                raise RuntimeError(f'{name}: its qmldir names files the package does not have: {absent}')
            # Qt Canvas Painter: not a word of it, in no file and in no library, when the package is built without it.
            named = [each.relative_to(prefix).as_posix() for each in sorted(prefix.rglob('*'))
                     if each.is_file() and b'CanvasPainter' in each.read_bytes()]
            if 'configurator' in has and bool(named) != (name != 'processor'):
                raise RuntimeError(f'{name}: Qt Canvas Painter is named in {named}')
            # Every header it installs, compiled from it alone.
            headers = sorted(each.relative_to(prefix / 'include').as_posix()
                             for each in (prefix / 'include').rglob('*.h*') if each.suffix in ('.h', '.hpp'))
            if headers:
                build = out / 'headers' / name
                run(name + '-headers-configure', [cmake, '-S', HERE / 'headers', '-B', build, *flags(name, prefix, *under),
                                                  '-DCOMPONENTS=' + ';'.join(found), '-DHEADERS=' + ';'.join(headers)])
                run(name + '-headers-build', [cmake, '--build', build])
            report['packages'][name] = {'has': found, 'headers': len(headers),
                                        'says': {each: why.strip() for each, (good, why) in answers.items() if not good}}
        # There, but not what it stands on: which part of what is missing is said.
        text = run('alone-found', [cmake, '-S', HERE / 'found', '-B', out / 'found/alone', *flags('reading', out / 'packages/reading', qt),
                                   '-DCOMPONENTS=reading;core', '-DNAMED_ONLY=ON'])
        if 'answer|reading|FALSE|   reading: it needs values, and it needs the Telemetry SDK\'s workbench' not in text or 'answer|core|TRUE|' not in text:
            raise RuntimeError('Without the SDK it does not say so:\n' + text)
        for name, (configuration, modules) in PROGRAMS.items():
            under = (sdk, qt) if CONFIGURATIONS[configuration][0] else (qt,)
            build = out / 'programs' / name
            run(f'program-{name}-configure', [cmake, '-S', HERE, '-B', build, *flags(configuration, out / 'packages' / configuration, *under),
                                              '-DPROGRAM=' + name.split('-')[0]])
            run(f'program-{name}-build', [cmake, '--build', build])
            linked = set(re.findall(r'[/\\](?:lib)?Qt6(\w+?)(?:\.dll|\.so|\.a|\.lib|\.framework)', (build / 'build.ninja').read_text(encoding='utf8')))
            linked.discard('EntryPoint')
            if linked != modules:
                raise RuntimeError(f'{name} links Qt\'s {sorted(linked)}, not {sorted(modules)}')
            report['programs'][name] = {'links': sorted(linked)}
            program = build / ('program' + SUFFIX)
            if name.startswith('plot'):
                carried, text = given(f'program-{name}', program, out / 'packages' / configuration)
                if {each for each in carried if each.startswith(GPL)} != modules & {'CanvasPainter'} or 'Quick' not in carried:
                    raise RuntimeError(f'{name}: given to others it carries Qt\'s {sorted(carried)}')
                report['programs'][name]['carries'] = sorted(carried)
            else:
                text = run(f'program-{name}-run', [program])
            if ('Own plot package checks=6 passed=1 warnings=0' if name.startswith('plot') else f'{name} works') not in text:
                raise RuntimeError(f'{name} said:\n{text[-4000:]}')
        report['passed'] = True
    except BaseException as error:
        report['error'] = str(error)
        raise
    finally:
        (out / 'summary.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(f"Packages: {report['layers']} files in their layers, {len(CONFIGURATIONS)} configurations, {len(PROGRAMS)} programs")


if __name__ == '__main__':
    main()
