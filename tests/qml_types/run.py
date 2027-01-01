#!/usr/bin/env python3
"""A program for only one firmware of its device, over the installed packages, as it lives: by names, then with
the device's description put into its project, refused by another firmware, its new description saved by
the program itself, built again; a Release of it; and one for two devices. MIT."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
from pathlib import Path
import re
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import SUFFIX, Installed

PROGRAM = 'typescheck'
WORDS = 'Qml types'


def files(project):
    """Every file a person has in the project, by its contents."""
    return {path.relative_to(project).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in project.rglob('*') if path.is_file() and 'build' not in path.relative_to(project).parts[0]}


with Installed(__doc__) as check:
    total = 0

    def configure(project, name, build='build', kind='Debug', *more):
        flags = [flag for flag in check.flags if not flag.startswith(('-DCMAKE_BUILD_TYPE=', '-DCMAKE_CXX_FLAGS_RELEASE='))]
        # The flags of a sanitizer are for whatever kind is built here.
        flags += [flag.replace('_RELEASE=', '=') for flag in check.flags if flag.startswith('-DCMAKE_CXX_FLAGS_RELEASE=')]
        return check.run(name + '-configure', [check.cmake, '-S', project, '-B', project / build, *flags, '-DCMAKE_BUILD_TYPE=' + kind,
                                               '-DCHECKS=' + HERE.parent.as_posix(), *more])

    def build(project, name, folder='build'):
        return check.run(name + '-build', [check.cmake, '--build', project / folder, '--parallel', '4'], 1200)

    def scenarios(project, *names, folder='build', at_once=3):
        global total
        with ThreadPoolExecutor(at_once) as pool:
            texts = list(pool.map(lambda one: check.run(f'{project.name}-{one}', [project / folder / (PROGRAM + SUFFIX), one], 240), names))
        total += sum(check.checks(WORDS, text) for text in texts)
        return texts

    def fresh(name):
        project = check.out / name
        shutil.copytree(HERE / 'program', project)
        return project

    # By names: no description, no types, and no word about them but one.
    project = fresh('one')
    said = configure(project, 'names')
    if 'no device/descriptor.bin, so values are used by name' not in said:
        raise RuntimeError('telemetry_program() does not say that the values are used by name:\n' + said[-3000:])
    build(project, 'names')
    scenarios(project, 'none', 'lost', 'table')
    descriptions = check.out / 'descriptions'
    descriptions.mkdir()
    check.run('descriptions', [project / 'build' / (PROGRAM + SUFFIX), '--descriptions', descriptions])

    # The description put in, and nothing else done: the next build has the types.
    before = files(project)
    (project / 'device').mkdir()
    shutil.copy(descriptions / 'right.bin', project / 'device/descriptor.bin')
    said = build(project, 'types')
    if 'Names of the device in ' + PROGRAM not in said:
        raise RuntimeError('The build does not look at the names of the program:\n' + said[-3000:])
    # The names of the program's QML files are held against it, those of the connection's file too.
    if not re.search(r'Device\.qml:7: warning: the device has nothing at "room/Dew"', said):
        raise RuntimeError('A name in Device.qml that the device lacks is not told of:\n' + said[-3000:])
    now = files(project)
    if {name: value for name, value in now.items() if name != 'device/descriptor.bin'} != before:
        raise RuntimeError(f'The types changed a file of the project: {sorted(set(now.items()) ^ set(before.items()))}')
    scenarios(project, 'refused', 'rows', 'others', 'undescribed', 'in-bar', 'alone', 'over', 'widths', 'plain')
    # One after another: these write into the project.
    for each in ('life', 'save-fails'):
        scenarios(project, each, at_once=1)
    if files(project) != now:
        raise RuntimeError('A Save that failed, and was put back, left something behind')
    saved, = scenarios(project, 'save', at_once=1)
    after = files(project)
    if {name for name in after if after[name] != now.get(name)} | (set(now) - set(after)) != {'device/descriptor.bin'}:
        raise RuntimeError('Save changed more than device/descriptor.bin')

    # What the window said of each change is what the build says of it.
    said = build(project, 'updated')
    told = {line for line in re.findall(r'(?:Values\.qml|Typed\.cpp):\d+: warning: (.+?)\r?$', said, re.M)}
    rows = dict((text, kind) for kind, text in re.findall(r'^ROW\t(\w+)\t(.+?)\r?$', saved, re.M))
    if len(rows) < 12 or not {'room/Tuning.f is new', 'room/Tuning.d is gone', 'room/Ramp.start is new and stands before hold'} <= set(rows):
        raise RuntimeError(f'The window told of {len(rows)} changes')
    for text, kind in rows.items():
        # What is gone is told as a name the device lacks.
        gone = re.fullmatch(r'(.+) is gone', text)
        printed = text in told or bool(gone and f'the device has nothing at "{gone[1]}"' in told)
        if printed != (kind == 'told'):
            raise RuntimeError(f'The window says of "{text}" that the build is {kind} about it, and it printed:\n' + '\n'.join(sorted(told)))
    print(f'What {len(rows)} rows said of the build is what it did', flush=True)
    scenarios(project, 'updated')

    # A Release knows nothing of the project.
    shutil.copy(descriptions / 'right.bin', project / 'device/descriptor.bin')
    configure(project, 'release', 'build-release', 'Release')
    build(project, 'release', 'build-release')
    if str(project / 'device').encode() in (project / 'build-release' / (PROGRAM + SUFFIX)).read_bytes().replace(b'/', b'\\' if SUFFIX else b'/'):
        raise RuntimeError('The Release holds the path of the project')
    scenarios(project, 'release', folder='build-release')

    # Two devices: a folder each, a file of the connection each, one line of CMake.
    project = fresh('two')
    for name, description in (('kitchen', 'right.bin'), ('hall', 'pump.bin')):
        (project / 'device' / name).mkdir(parents=True)
        shutil.copy(descriptions / description, project / 'device' / name / 'descriptor.bin')
    configure(project, 'two', 'build', 'Debug', '-DTWO=ON')
    build(project, 'two')
    scenarios(project, 'two', 'unsaid')
    now = files(project)
    scenarios(project, 'another', at_once=1)
    if files(project) != now:
        raise RuntimeError('Something else than the one description was written, or was not put back')
    check.passed(WORDS, total, 470)
