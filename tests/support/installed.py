"""What a check of the installed packages needs: a directory of its own, the
tools, its programs built against the prefixes alone, and a report. MIT.

    check = Installed(__doc__)
    with check:
        check.build('check', HERE)
        check.run_check('check', 'telemetry_qml_life_check', 'Qml life', 4000)
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import own_names

ROOT = Path(__file__).resolve().parents[2]
SUFFIX = '.exe' if os.name == 'nt' else ''
SANITIZED = ('-DCMAKE_CXX_FLAGS_RELEASE=-O1 -g -DNDEBUG -fsanitize=address,undefined '
             '-fno-sanitize-recover=all -fno-omit-frame-pointer')


class Installed:
    def __init__(self, description, prefixes=('sdk', 'ux', 'qt')):
        parser = argparse.ArgumentParser(description=description)
        for name in ('--build-dir', *('--' + prefix + '-prefix' for prefix in prefixes)):
            parser.add_argument(name, required=True, type=Path)
        for name, tool in (('--cxx', 'g++'), ('--cmake', 'cmake'), ('--ninja', 'ninja')):
            parser.add_argument(name, default=tool)
        # Over sanitized packages the programs must be too.
        parser.add_argument('--sanitize', action='store_true')
        args = parser.parse_args()
        self.out = args.build_dir.resolve()
        self.prefix = {name: getattr(args, name + '_prefix').resolve() for name in prefixes}
        if any(self.out == base or base in self.out.parents or self.out in base.parents
               for base in (ROOT, *self.prefix.values())):
            parser.error('--build-dir must be outside the sources and the installed prefixes')
        if self.out.exists() and any(self.out.iterdir()):
            parser.error('--build-dir must be new or empty')
        self.out.mkdir(parents=True, exist_ok=True)
        self.cxx, self.cmake, ninja = (str(Path(shutil.which(tool) or tool).absolute())
                                       for tool in (args.cxx, args.cmake, args.ninja))
        # No window is shown, and nothing of this computer's is read.
        self.environment = dict(os.environ, QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1')
        for name in ('QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QUICK_CONTROLS_STYLE', 'QT_LOGGING_RULES'):
            self.environment.pop(name, None)
        self.environment['PATH'] = os.pathsep.join((str(Path(self.cxx).parent), str(self.prefix['qt'] / 'bin'),
                                                    self.environment.get('PATH', '')))
        if os.name == 'nt':
            self.environment['QT_QPA_FONTDIR'] = str(Path(os.environ.get('WINDIR', r'C:\Windows')) / 'Fonts')
        self.flags = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + self.cxx,
                      '-DCMAKE_MAKE_PROGRAM=' + ninja, '-DCMAKE_PREFIX_PATH=' + ';'.join(map(str, self.prefix.values())),
                      '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF',
                      '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF', *([SANITIZED] if args.sanitize else [])]
        self.report = {'passed': False, 'commands': []}

    def __enter__(self):
        return self

    def __exit__(self, kind, error, trace):
        self.report['passed'] = error is None
        if error is not None:
            self.report['error'] = str(error)
        (self.out / 'summary.json').write_text(json.dumps(self.report, indent=2) + '\n', encoding='utf8')

    def run(self, name, command, timeout=900, cwd=None):
        """Its output, kept in name.log too; an error when it ended with one."""
        try:
            result = subprocess.run([str(part) for part in command], cwd=cwd or self.out, env=self.environment, encoding='utf8',
                                    errors='replace', stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        except subprocess.TimeoutExpired as late:
            # How far it came is all there is to go by.
            text = late.stdout or ''
            text = text if isinstance(text, str) else text.decode('utf8', 'replace')
            (self.out / (name + '.log')).write_text(text, encoding='utf8')
            raise RuntimeError(f'{name} did not end within {timeout} s:\n{text[-4000:]}') from None
        (self.out / (name + '.log')).write_text(result.stdout, encoding='utf8')
        self.report['commands'].append({'name': name, 'returncode': result.returncode})
        print(f'{name}: {result.returncode}', flush=True)
        if result.returncode:
            # A sanitizer's report begins with the cause (the direct leak, the first
            # error's stack); the tail alone loses it, so both are said.
            text = result.stdout
            start = min((at for at in (text.find('==ERROR'), text.find('Direct leak'), text.find('runtime error'))
                         if at >= 0), default=-1)
            head = f'{text[start:start + 6000]}\n...\n' if 0 <= start < len(text) - 8000 else ''
            raise RuntimeError(f'{name} failed:\n{head}{text[-8000:]}')
        return result.stdout

    def build(self, name, source, *options):
        """A program of its own in the directory name, over the packages alone."""
        build = self.out / name
        self.run(name + '-configure', [self.cmake, '-S', source, '-B', build, *self.flags, *options])
        self.run(name + '-build', [self.cmake, '--build', build, '--parallel', '2'])
        commands = (build / 'compile_commands.json').read_text(encoding='utf8').replace('\\\\', '/')
        if (ROOT / 'lib').as_posix() in commands:
            raise RuntimeError(name + ' reads the library from its sources, not from the installed package')
        return build

    def run_check(self, name, program, words, least, *arguments, timeout=180):
        """A check that says "<words> checks=<n> ... warnings=<n>" at its end."""
        text = self.run(name + '-run', [self.out / name / (program + SUFFIX), *arguments], timeout)
        self.passed(words, self.checks(words, text), least)
        return text

    def run_scenarios(self, name, program, words, least, *, at_once=3, timeout=120):
        """The same for a program that runs one scenario by its name and says the
        names with --list (tests/qml_session/PanelChecks.hpp): each in a process
        with a time limit and a log of its own, a few at once; least is their sum."""
        path = self.out / name / (program + SUFFIX)
        names = self.run(program + '-list', [path, '--list'], 60).split()
        with ThreadPoolExecutor(at_once) as pool:
            texts = list(pool.map(lambda one: self.run(f'{program}-{one}', [path, one], timeout), names))
        self.passed(words, sum(self.checks(words, text) for text in texts), least)

    @staticmethod
    def checks(words, text):
        found = re.search(re.escape(words) + r' checks=(\d+)(?: \w+=\d+)* warnings=(\d+)', text)
        if not found or not int(found[1]) or int(found[2]):
            raise RuntimeError(f'{words} did not reach its checks without a warning:\n{text[-4000:]}')
        return int(found[1])

    def passed(self, words, checks, least):
        if checks < least:
            raise RuntimeError(f'{words}: {checks} checks, fewer than {least}')
        self.report['checks'] = checks
        print(f'{words}: {checks} checks passed', flush=True)
