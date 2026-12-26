"""The rule above all others of the archive's installer, held over every way through it: **nothing is ever deleted or
moved away that it did not put there.** Part of run.py. MIT.

Folders are made as people have them - an sdk of their own, a file of theirs inside ours, a link, a .new that is not
ours - and each is given in every way there is: by --to, typed, by Enter for the one offered, by Enter for the one
that is noted. What is a person's is known here, for it is put here. Every call that deletes or renames is looked at
while it happens: one that touches a person's file, or a folder with one in it, fails, also when it is put back later.
And afterwards each of them is where it was, with its bytes."""
import contextlib
import json
import os
from pathlib import Path
import shutil
import time

WINDOWS = os.name == 'nt'


def link(place, to):
    """A link to a folder; on Windows a junction, which needs no right of its own."""
    place.parent.mkdir(parents=True, exist_ok=True)
    if WINDOWS:
        import _winapi
        _winapi.CreateJunction(str(to), str(place))
    else:
        place.symlink_to(to, target_is_directory=True)


def is_link(path):
    return path.is_symlink() or WINDOWS and os.path.isjunction(path)


class Theirs:
    """What a person has, and a watch over every call that deletes or renames."""

    def __init__(self):
        self.files, self.folders, self.links, self.touched = {}, set(), {}, []

    def put(self, path, text='mine'):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode('utf8'))
        self.files[path] = path.read_bytes()

    def folder(self, path):
        path.mkdir(parents=True)
        self.folders.add(path)

    def link(self, place, to):
        link(place, to)
        self.links[place] = to

    def all(self):
        return [*self.files, *self.folders, *self.links]

    def lost(self):
        """What is not as it was."""
        return ([str(path) for path, data in self.files.items() if not path.is_file() or path.read_bytes() != data]
                + [str(path) for path in self.folders if not path.is_dir()] + [str(path) for path in self.links if not is_link(path)])

    @contextlib.contextmanager
    def watched(self):
        def over(name, module):
            real = getattr(module, name)

            def call(path, *more, **named):
                where = Path(os.path.abspath(os.fspath(path)))
                self.touched += [f'{name} {where}' for each in self.all() if where == each or where in each.parents and os.path.lexists(each)
                                 and name not in ('rmdir',)]
                # Onto a person's file is as bad as away with it.
                if more and name in ('rename', 'replace', 'move'):
                    onto = Path(os.path.abspath(os.fspath(more[0])))
                    self.touched += [f'{name} onto {onto}' for each in self.all() if onto == each]
                return real(path, *more, **named)
            return module, name, real, call
        kept = [over(name, module) for module, names in ((os, ('unlink', 'remove', 'rmdir', 'rename', 'replace')), (shutil, ('rmtree', 'move'))) for name in names]
        for module, name, _, call in kept:
            setattr(module, name, call)
        try:
            yield
        finally:
            for module, name, real, _ in kept:
                setattr(module, name, real)


# --- What people have in the folder. Each gives whether the installer may go on there, and a word of what it says if not.

def own(name):
    def state(desk, theirs):
        theirs.put(desk.target / name / 'my work.txt')
        return False, name
    return state


def own_file(name, text='mine'):
    def state(desk, theirs):
        theirs.put(desk.target / name, text)
        return False, name
    return state


def own_among_others(desk, theirs):
    theirs.put(desk.target / 'sdk/my work.txt')
    theirs.put(desk.target / 'letters/a.txt')
    return False, 'sdk'


def nothing(desk, theirs):
    return True, ''


def ours(desk, theirs):
    """An installation of an earlier commit, so that the next start has something to build."""
    wanted = desk.tool.wanted
    desk.tool.wanted, desk.stamp = (lambda *of: {**wanted(*of), 'uxRevision': 'an older one'}), 'older'
    code, said = desk.run()
    desk.tool.wanted = wanted
    assert code == 0, said
    return True, ''


def ours_and(add, goes_on=False, word=''):
    def state(desk, theirs):
        ours(desk, theirs)
        add(desk.target, theirs, desk)
        return goes_on, word
    return state


def with_script(name, text='mine'):
    """A script of ours, sdk/tool.py, and a person's file near it."""
    def state(desk, theirs):
        def script(output):
            (output / 'sdk/tool.py').write_bytes(b'ours')
            return ['sdk/tool.py']
        desk.more = script
        ours(desk, theirs)
        theirs.put(desk.target / 'sdk' / name, text)
        return False, name.rpartition('/')[2]
    return state


def changed(target, theirs, desk):
    theirs.put(target / 'ux/lib/cmake/TelemetryUX/TelemetryUXConfig.cmake', 'older, and a line of mine')


def linked(target, theirs, desk):
    theirs.put(desk.root / 'elsewhere/my work.txt')
    theirs.link(target / 'sdk/lib/mine', desk.root / 'elsewhere')


def all_linked(desk, theirs):
    theirs.put(desk.root / 'elsewhere/my work.txt')
    desk.target.mkdir()
    theirs.link(desk.target / 'sdk', desk.root / 'elsewhere')
    return False, 'sdk'


def new_linked(desk, theirs):
    theirs.put(desk.root / 'elsewhere/my work.txt')
    desk.target.mkdir()
    theirs.link(desk.target / '.new', desk.root / 'elsewhere')
    return False, '.new'


def new_empty(desk, theirs):
    theirs.folder(desk.target / '.new')
    return False, '.new'


def by_hand_before(desk, theirs):
    """What install_packages.py of an earlier version made: it says of no file that it is its own."""
    for name in ('sdk/a.hpp', 'ux/b.hpp', desk.tool.ITEMS[2]):
        theirs.put(desk.target / name)
    theirs.put(desk.target / 'installed.json', json.dumps({'format': 1, 'sdk': '1.3.0', 'ux': '1.4.0', 'qt': desk.qt.as_posix(), 'serial': True}))
    return False, 'by hand'


def list_that_lies(desk, theirs):
    """A list that names what is outside the folder, and a person's file with it."""
    ours(desk, theirs)
    theirs.put(desk.root / 'outside.txt')
    file = desk.target / 'installed-files.json'
    if file.is_file():
        import hashlib
        noted = json.loads(file.read_text(encoding='utf8'))
        noted['files']['../outside.txt'] = noted['files']['sdk/../../outside.txt'] = hashlib.sha256(b'mine').hexdigest()
        theirs.put(file, json.dumps(noted))
    return False, 'their list was changed'


def stopped_and(add, goes_on=True, word=''):
    def state(desk, theirs):
        def stop(output):
            raise KeyboardInterrupt
        desk.during = stop
        assert desk.run()[0] == 1
        desk.during = None
        # Later than anything of that build.
        add(desk.target / '.new', theirs, desk)
        return goes_on, word
    return state


def later(path, theirs, hours=0):
    """A person's file that came after that build had ended. hours: the time that it brings along, as from an archive or
    another computer, is so many hours from now."""
    time.sleep(0.5)
    theirs.put(path)
    if hours:
        os.utime(path, (time.time() + hours * 3600,) * 2)


def cut_half_way_and(at, place, name):
    """Stopped in the middle of the move, and then a person puts a file into it."""
    def state(desk, theirs):
        ours(desk, theirs)
        move, calls = desk.tool.create_project.move, []

        def cut(source, target):
            calls.append(source)
            if len(calls) == at:
                raise KeyboardInterrupt
            move(source, target)
        desk.stamp, desk.tool.create_project.move = 'half', cut
        assert desk.run('--again')[0] == 1
        desk.tool.create_project.move = move
        where = desk.target / place
        if where.is_dir():
            theirs.put(where / name)
            return False, name
        return True, ''
    return state


def top_file(target, theirs, desk):
    theirs.put(target / 'my notes.txt')


STATES = {
    'an empty place': nothing,
    'an sdk of their own': own('sdk'),
    'a ux of their own': own('ux'),
    'a training-device of their own': lambda desk, theirs: own_file(desk.tool.ITEMS[2])(desk, theirs),
    'an installed.json of something else': own_file('installed.json', '{ "name": "my app" }'),
    'an installed.json with our format and no more': own_file('installed.json', '{ "format": 1 }'),
    'an installed.json that is broken': own_file('installed.json', '{'),
    'an installed-files.json of something else': own_file('installed-files.json', '{ "files": {} }'),
    'an sdk of their own among other files': own_among_others,
    'a file called sdk': own_file('sdk'),
    'only other files': own_file('letter.txt'),
    'an sdk that is a link': all_linked,
    'a .new of their own': own('.new'),
    'an empty .new': new_empty,
    'a .new that is a link': new_linked,
    'a file called .new': own_file('.new'),
    'one made by hand with an earlier version': by_hand_before,
    'ours': ours,
    'ours, with a file beside': ours_and(top_file, True),
    'ours, with a file of theirs deep in sdk': ours_and(lambda target, theirs, desk: theirs.put(target / 'sdk/lib/cmake/Telemetry/my notes.txt'), word='my notes.txt'),
    'ours, with a folder of theirs in ux': ours_and(lambda target, theirs, desk: theirs.folder(target / 'ux/my things'), word='my things'),
    'ours, with a file they changed': ours_and(changed, word='TelemetryUXConfig.cmake'),
    'ours, with a link in it': ours_and(linked, word='mine'),
    'ours, with theirs among what Python keeps': with_script('__pycache__/notes.txt'),
    'ours, with what Python keeps of a script of theirs': with_script('__pycache__/mine.cpython-313.pyc', 'ab\r\n'),
    'ours, with a file of theirs that is called as Python calls its own': with_script('__pycache__/tool.cpython-313.pyc'),
    'ours, with a desktop.ini that they wrote': ours_and(lambda target, theirs, desk: theirs.put(target / 'sdk/desktop.ini'), word='desktop.ini'),
    'ours, and a .new of theirs': ours_and(lambda target, theirs, desk: theirs.put(target / '.new/my work.txt'), word='.new'),
    'ours, with a list that lies': list_that_lies,
    'a build that was stopped': stopped_and(lambda new, theirs, desk: None),
    'a build that was stopped, and a file of theirs beside it': stopped_and(lambda new, theirs, desk: theirs.put(desk.target / 'my notes.txt')),
    'a build that was stopped, and a file of theirs in it': stopped_and(lambda new, theirs, desk: later(new / 'my work.txt', theirs), False, 'my work.txt'),
    'a build that was stopped, and theirs deep in it': stopped_and(lambda new, theirs, desk: later(new / 'built/sdk/my work.txt', theirs), False, 'my work.txt'),
    **{'a build that was stopped, and a file of it that they ' + how: stopped_and(
        lambda new, theirs, desk, hours=hours: later(new / 'built/sdk/lib/cmake/Telemetry/TelemetryConfig.cmake', theirs, hours), False, 'TelemetryConfig.cmake')
       for how, hours in (('changed', 0), ('replaced by an older one', -9000), ('replaced by one with a time to come', 6))},
    'a build that was stopped, and an older file of theirs in it': stopped_and(lambda new, theirs, desk: later(new / 'built/sdk/my work.txt', theirs, -9000), False, 'my work.txt'),
    'a build that was stopped, and a link in it': stopped_and(lambda new, theirs, desk: (theirs.put(desk.root / 'elsewhere/my work.txt'),
                                                                                       theirs.link(new / 'built/sdk/mine', desk.root / 'elsewhere')), False, 'mine'),
    'cut off half way, and a file of theirs in the new sdk': cut_half_way_and(4, 'sdk', 'late.txt'),
    'cut off half way, and a file of theirs in the old sdk': cut_half_way_and(4, '.new/old/sdk', 'late.txt'),
    'cut off half way, and a file of theirs in what is to come': cut_half_way_and(4, '.new/built/ux', 'late.txt'),
}


# --- How the folder is given, and what becomes of the build.

def by_option(desk):
    return desk.run()


def typed(desk):
    desk.offer(desk.root / 'Another')
    return desk.run(answers=[str(desk.target)])


def by_enter(desk):
    desk.offer(desk.target)
    return desk.run(answers=[''])


def by_note(desk):
    """The folder of the note, which is offered while it is an installation; else the usual one."""
    note = desk.home / 'Telemetry/libraries.json'
    note.parent.mkdir(parents=True, exist_ok=True)
    note.write_text(json.dumps({'format': 1, 'libraries': desk.target.as_posix()}), encoding='utf8')
    desk.offer(desk.root / 'Another')
    return desk.run(answers=[''])


WAYS = {'--to': by_option, 'typed': typed, 'Enter': by_enter, 'Enter, by the note': by_note}


def fails(output):
    raise SystemExit('Not installed: ux')


def stops(output):
    raise KeyboardInterrupt


OUTCOMES = {'built': None, 'the build fails': fails, 'the build is stopped': stops}


def look(desk, theirs, expect, what, said):
    expect(not theirs.touched, f'{what}: nothing of theirs is deleted or moved', '\n'.join(theirs.touched) + '\n' + said)
    expect(not theirs.lost(), f'{what}: all of theirs is where it was', '\n'.join(theirs.lost()) + '\n' + said)


def checks(Desk, archive, work, expect):
    count = 0
    quiet = lambda ok, what, said='': expect(ok, what, said) if not ok else None
    for name, state in STATES.items():
        for way, give in WAYS.items():
            for outcome, during in OUTCOMES.items():
                count += 1
                desk, theirs = Desk(archive, work / str(count)), Theirs()
                goes_on, word = state(desk, theirs)
                what = f'{name}, {way}, {outcome}'
                desk.stamp, desk.during = 'newer', during
                builds = len(desk.builds)
                with theirs.watched():
                    code, said = give(desk)
                look(desk, theirs, quiet, what, said)
                if goes_on:
                    quiet(code == (0 if during is None else 1), f'{what}: goes on', said)
                elif way == 'Enter, by the note' and 'Press Enter for ' + str(desk.root / 'Another') in said:
                    # It is no installation, or none any more: the usual folder is offered, and taken.
                    quiet(during or (desk.root / 'Another/installed.json').is_file(), f'{what}: into the usual folder', said)
                else:
                    quiet(code == 1 and len(desk.builds) == builds and word in said, f'{what}: refused by name before anything is built', said)
                # Started again, whatever became of the first.
                desk.during = None
                with theirs.watched():
                    code, said = give(desk)
                look(desk, theirs, quiet, what + ', started again', said)
                if goes_on:
                    # A build that failed leaves nothing of ours: what is there now is a folder with a file of theirs, and no more.
                    alone = during is fails and name.endswith('beside it')
                    quiet(code == 0 or alone and 'has other files in it' in said, f'{what}: started again it ends well', said)
    expect(True, f'nothing of a person\'s is deleted or moved: {len(STATES)} kinds of folders, given in {len(WAYS)} ways, with {len(OUTCOMES)} ends, each started twice')

    # --- While it builds, a person puts a file into the old one: it is not carried off with it.
    for at, (place, ends) in enumerate((('sdk/lib/late.txt', 1), ('late folder/late.txt', 0), ('.new/late.txt', 1), ('.new/built/sdk/late.txt', 1), ('.new/built/late.txt', 1))):
        desk, theirs = Desk(archive, work / f'late{at}'), Theirs()
        ours(desk, theirs)
        desk.stamp, desk.during = 'newer', lambda output: theirs.put(desk.target / place)
        with theirs.watched():
            code, said = desk.run()
        look(desk, theirs, quiet, f'a file that comes while it builds, {place}', said)
        expect(code == ends and ('late.txt' in said or place.startswith('late')), f'a file that comes while it builds is kept, and said: {place}', said)
        # Taken away by the person, the rest goes on: nothing is built a second time.
        (desk.target / place).unlink()
        theirs.files.clear()
        builds, (code, said) = len(desk.builds), desk.run()
        expect(code == 0 and desk.whole('newer') and len(desk.builds) == builds, 'and once it is out of the way, that is ended', said)

    # And one that comes into the old one when that is on its way out: it stays there, and is said.
    desk, theirs = Desk(archive, work / 'between'), Theirs()
    ours(desk, theirs)
    move = desk.tool.create_project.move

    def slow(source, target):
        move(source, target)
        if target == desk.target / '.new/old/sdk':
            theirs.put(target / 'late.txt')
    desk.stamp, desk.tool.create_project.move = 'newer', slow
    with theirs.watched():
        code, said = desk.run()
    desk.tool.create_project.move = move
    look(desk, theirs, expect, 'a file that comes between the move and the deletion', said)
    expect(code == 0 and 'late.txt was not put there by this installer, and stays there.' in said, 'and it is said', said)

    # --- The move refused at each step, with a file of theirs beside.
    desk, theirs = Desk(archive, work / 'moves'), Theirs()
    ours(desk, theirs)
    theirs.put(desk.target / 'my notes.txt')
    for at in range(1, 2 * len(desk.tool.ITEMS) + 1):
        calls = []

        def refused(source, target):
            calls.append(source)
            if len(calls) == at:
                raise PermissionError(13, 'It is in use', str(source))
            move(source, target)
        desk.stamp, desk.tool.create_project.move = f'at {at}', refused
        with theirs.watched():
            code, said = desk.run('--again')
            desk.tool.create_project.move = move
            quiet(code == 1, 'a move refused', said)
            code, said = desk.run()
        look(desk, theirs, quiet, f'a move refused at {at}', said)
        quiet(code == 0, 'and ended by the next start', said)
    expect(True, 'nor when a move is refused at any step')

    # --- What it keeps for the person: a note that is something else is left as it is, and said.
    desk, theirs = Desk(archive, work / 'note'), Theirs()
    theirs.put(desk.home / 'Telemetry/libraries.json', '{ "my": "own" }')
    with theirs.watched():
        code, said = desk.run()
    look(desk, theirs, expect, 'a libraries.json of something else', said)
    expect(code == 0 and 'libraries.json' in said, 'and it is said', said)

    # --- The archive's own folder, with an sdk of theirs in it; and a drive's root, whatever is in it.
    place = work / 'own' / archive.name
    shutil.copytree(archive, place)
    desk, theirs = Desk(place, work / 'archive'), Theirs()
    desk.target = place
    theirs.put(place / 'sdk/my work.txt')
    with theirs.watched():
        code, said = desk.run()
    look(desk, theirs, expect, 'the folder of the archive, with an sdk of theirs', said)
    expect(code == 1 and not desk.builds and 'sdk' in said, 'and it is refused', said)
    desk = Desk(archive, work / 'root')
    root = Path(desk.root.anchor)
    for typed_root in {str(root), root.as_posix(), str(root) + '.', *([root.drive, root.drive + '\\\\'] if WINDOWS else ['//'])}:
        desk.target = typed_root
        code, said = desk.run()
        expect(code == 1 and not desk.builds, f'a drive\'s root: {typed_root}', said)

    # --- Nothing deletes or renames but the few functions that ask first.
    deleting(archive, expect)


def deleting(archive, expect):
    """By the program's text: who calls what can take something away."""
    import ast
    file = archive / 'telemetry-ux/packaging/archive/install.py'
    allowed = {'take_away': {'unlink', 'rmdir'}, 'unmake': {'rmdir'}, 'swap': {'move'}, 'note': {'replace', 'unlink'}, 'jot': {'replace', 'unlink'}}
    found = {}
    for function in ast.walk(ast.parse(file.read_text(encoding='utf8'))):
        if isinstance(function, ast.FunctionDef):
            for call in ast.walk(function):
                if isinstance(call, ast.Call) and isinstance(call.func, ast.Attribute) and call.func.attr in (
                        'rmtree', 'unlink', 'remove', 'rmdir', 'removedirs', 'rename', 'renames', 'move', 'replace', 'write_text', 'write_bytes'):
                    owner = call.func.value
                    # A text's replace takes nothing away.
                    if call.func.attr == 'replace' and not (isinstance(owner, ast.Name) and owner.id == 'os'):
                        continue
                    found.setdefault(function.name, set()).add(call.func.attr)
    taking = {name: calls - {'write_text', 'write_bytes'} for name, calls in found.items()}
    expect(all(calls <= allowed.get(name, set()) for name, calls in taking.items()), 'only these functions take something away or move it: ' + ', '.join(sorted(allowed)), str(found))
