"""Who takes a device's name from a connection by himself. A device is called the same everywhere because one function says
what it is called, deviceHere() of <Telemetry/UX/DeviceHere.hpp> with shown() and words() of what it gives, and
TelemetrySession.shownName in QML. Whoever reads `deviceName` of a session instead has the name the device says, which is
right in a few places only: each of them stands in a list, with why. MIT."""
import re

# A connection's or a session's own name for its device, in C++ and in QML, also from inside the session.
ASKED = re.compile(r'(?i)\b(?:\w*(?:session|connection)\w*|device|dev)(?:\(\))?(?:->|\.)deviceName\b|(?<![\w.>:])deviceName\(\)(?!\s*const)')
# What a device says of itself, filled from a connection by hand.
FILLED = re.compile(r'DeviceSaid\b[^;{]*\{[^}]*(?:deviceName|deviceId)\(\)\s*,')
# A device's name in a sentence, and .arg() once more after it: that one goes into a "%1" that a person's name has in it.
CHAINED = re.compile(r'\.arg\((?:[^()]|\([^()]*\))*\b(?:(?:deviceName|shownName|deviceTitle|titleDevice|lookingFor|missingOn)\b|(?:it|owner)\.device\b|(?:nameAndId|whose|shown|called)(?=\())(?:[^(),]|\([^()]*\))*\)\s*\.arg\(')


def chained(root, folders):
    """Lines that go on with .arg() after a device's name: every value of a sentence goes in at once, or the name last."""
    return [f'{path.relative_to(root).as_posix()}:{number}: {line.strip()}' for folder in folders for path in sorted((root / folder).rglob('*'))
            if path.suffix in ('.cpp', '.hpp', '.qml', '.js')
            for number, line in enumerate(path.read_text(encoding='utf8').splitlines(), 1) if CHAINED.search(line.split('//')[0])]


def outside(root, folders, allowed):
    """Lines that ask past the one place and are not allowed: 'file:line: text'. allowed: {file: [(part of the line, why)]};
    one of them that is there no more is told too, so that the list stays true."""
    found, used = [], set()
    for folder in folders:
        for path in sorted((root / folder).rglob('*')):
            if path.suffix not in ('.cpp', '.hpp', '.qml', '.js'):
                continue
            name = path.relative_to(root).as_posix()
            for number, line in enumerate(path.read_text(encoding='utf8').splitlines(), 1):
                code = line.split('//')[0]
                if not (ASKED.search(code) or FILLED.search(code)):
                    continue
                for part, _ in allowed.get(name, ()):
                    if part in code:
                        used.add((name, part))
                        break
                else:
                    found.append(f'{name}:{number}: {line.strip()}')
    gone = [f'{name}: no line has "{part}" any more' for name, parts in allowed.items() for part, _ in parts if (name, part) not in used]
    return found + gone
