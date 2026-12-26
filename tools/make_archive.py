#!/usr/bin/env python3
"""The one archive of a release: Telemetry UX, the SDK and the part of COBS that the serial port needs,
as sources, with Install.bat and install.sh, which build them once (packaging/archive). MIT.

    python telemetry-ux/tools/make_archive.py --sdk telemetry-sdk --cobs cobs --output .

makes telemetry-ux-<version>.zip. The sources are those of git, never those of the folders: the commit of
this checkout, and of the SDK and COBS the ones that .github/release-pair.json names. What is not committed
is not in it, and which files a checkout has at the moment does not matter. Which commits they are stands
in revisions.json beside them.

The same commits give the same bytes, with one Python: nothing in it says when or where it was made."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import posixpath
import re
import subprocess
import sys
import tarfile
import time
import zipfile


UX = Path(__file__).absolute().parents[1]
# Of COBS only what the SDK's serial transport is built from, and its licence. The rest of it are records of measurements,
# 60 MB of them.
COBS = re.compile(r'LICENSE|THIRD_PARTY_NOTICES\.md|src/(cobs|crc|wire)/(?!(.+/)?tests/).+\.(h|hpp|cpp)')
# The files on top of the archive, from packaging/archive.
TOP = ('Install.bat', 'install.sh', 'README.txt')
# Windows' own unpacking refuses a longer path than 259 letters, and people unpack into Downloads.
LONGEST = 259 - len(r'C:\Users\somebody.longer\Downloads\telemetry-ux-1.10.10') - 1


def git(repository, *arguments):
    done = subprocess.run(['git', '-C', str(repository), *arguments], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if done.returncode:
        raise SystemExit(f'git {arguments[0]} in {repository}: ' + done.stderr.decode('utf8', 'replace').strip())
    return done.stdout


def files(repository, revision):
    """{path: (bytes, whether it is a program)} of a commit, with the line ends its .gitattributes says and no others."""
    packed = git(repository, '-c', 'core.autocrlf=false', '-c', 'core.eol=lf', 'archive', '--format=tar', revision)
    found = {}
    with tarfile.open(fileobj=io.BytesIO(packed)) as archive:
        for member in archive:
            if member.isfile():
                found[member.name] = (archive.extractfile(member).read(), bool(member.mode & 0o100))
            elif not member.isdir():
                raise SystemExit(f'{member.name} of {repository} is a link: Windows unpacks it as something else')
    return found


def leads_nowhere(content):
    """The first include of COBS that is not in the archive: it takes a part of that repository, and the part may grow."""
    for path, (data, _) in sorted(content.items()):
        if path.startswith('cobs/src/'):
            for name in re.findall(rb'^\s*#\s*include\s+"([^"]+)"', data, re.M):
                name = name.decode('utf8')
                places = (posixpath.join(posixpath.dirname(path), name), 'cobs/src/' + name, 'telemetry-sdk/lib/delegate/' + name)
                if not any(posixpath.normpath(place) in content for place in places):
                    return f'{path} includes "{name}"'
    return None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--sdk', type=Path, default=UX.parent / 'telemetry-sdk', help='a telemetry-sdk checkout (beside this one)')
    parser.add_argument('--cobs', type=Path, default=UX.parent / 'cobs', help='a cobs checkout (beside this one)')
    parser.add_argument('--output', type=Path, default=Path('.'), help='the folder for the archive')
    parser.add_argument('--sdk-revision', help='another commit of the SDK than the pinned one, for a trial')
    args = parser.parse_args(argv)
    pinned = json.loads(git(UX, 'show', 'HEAD:.github/release-pair.json'))
    chosen = {'telemetry-ux': (UX, 'HEAD'), 'telemetry-sdk': (args.sdk, args.sdk_revision or pinned['sdkRevision']),
              'cobs': (args.cobs, pinned['cobsRevision'])}
    revisions, content = {}, {}
    for name, (repository, revision) in chosen.items():
        revisions[name] = git(repository, 'rev-parse', '--verify', revision + '^{commit}').decode('ascii').strip()
        for path, file in files(repository, revisions[name]).items():
            if name != 'cobs' or COBS.fullmatch(path):
                content[f'{name}/{path}'] = file
    missing = leads_nowhere(content)
    if missing:
        raise SystemExit(f'{missing}, which is not in the archive: COBS in {Path(__file__).name} names what is taken')
    if git(UX, 'status', '--porcelain', '--untracked-files=no').strip():
        print('Not in the archive: what is changed here and not committed', file=sys.stderr)

    version = content['telemetry-ux/VERSION'][0].decode('ascii').strip()
    for name in TOP:
        data, _ = content['telemetry-ux/packaging/archive/' + name]
        content[name] = (data.replace(b'@VERSION@', version.encode('ascii')), name.endswith('.sh'))
    content['revisions.json'] = ((json.dumps({'format': 1, 'version': version, **revisions}, indent=2) + '\n').encode('ascii'), False)
    long = max(content, key=len)
    if len(long) > LONGEST:
        raise SystemExit(f'Too long for Windows, {len(long)} letters: {long}')

    # Everything has one day, two before the commit's. A zip has no time zone: with the commit's own time the files would be
    # hours ahead where it is unpacked west of here on the day of the release.
    when = (*time.gmtime(int(git(UX, 'show', '-s', '--format=%ct', 'HEAD')) - 2 * 24 * 3600)[:3], 0, 0, 0)
    folder = f'telemetry-ux-{version}/'
    args.output.mkdir(parents=True, exist_ok=True)
    target = args.output / f'telemetry-ux-{version}.zip'
    with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(content):
            data, runs = content[path]
            entry = zipfile.ZipInfo(folder + path, when)
            entry.create_system, entry.compress_type = 3, zipfile.ZIP_DEFLATED
            entry.external_attr = (0o100755 if runs else 0o100644) << 16
            archive.writestr(entry, data)
    data = target.read_bytes()
    print(f'{target}: {len(content)} files, {len(data) / 1e6:.1f} MB, SHA-256 {hashlib.sha256(data).hexdigest()}')
    for name, revision in revisions.items():
        print(f'  {name} {revision}')
    return target


if __name__ == '__main__':
    main()
