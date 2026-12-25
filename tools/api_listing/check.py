#!/usr/bin/env python3
"""Regenerate api/listing.txt and hold it to the committed copy and to the base branch.

The listing is the frozen surface of the library (version 1.0.0): the members of the
installed .qmltypes of the QML modules Telemetry, Telemetry.Recording, Telemetry.UX and
TelemetryDark (normalised: no line numbers, no accessor names), the type lines of their
installed qmldir (so an internal mark is part of it), the root-level property, signal
and function lines of every public QML file, Telemetry.Serial (read from its header,
because the job that checks this has no Qt SerialPort to build it), the lines of
web/*.d.ts with the npm package's exports, and the installed header paths.

A pull request may add lines; a removed or changed line needs a higher major VERSION and a
changed MIGRATION.md in the same pull request, unless a pattern of the base's
api/unfrozen.txt covers it: that is what may still change. A line the base has frozen cannot
be covered later; taking a pattern out freezes its lines. It holds the signatures that are listed
and nothing else: a change inside a C++ signature the listing does not carry (a default
argument, a narrowed template) and every change of behaviour stay with the suites.
The same shape as the SDK's tools/api_listing/check.py.
Authors: Ruslan Kovtun (shpegun60), codexAi. SPDX-License-Identifier: MIT.
"""
import argparse
import difflib
import fnmatch
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
LISTING = ROOT / "api/listing.txt"
NOTES = "MIGRATION.md"
QML = ROOT / "lib/qml"
# The module, where its files are installed (under lib/qml) and where its sources are.
MODULES = (("Telemetry", "Telemetry"), ("Telemetry.Recording", "Telemetry/Recording"),
           ("Telemetry.UX", "Telemetry/UX"), ("TelemetryDark", "TelemetryDark"))


def tokens(text):
    return re.findall(r'"(?:[^"\\]|\\.)*"|[{}\[\]:;,]|[^\s{}\[\]:;,"]+', re.sub(r"//[^\n]*", "", text))


def parse(text):
    """A .qmltypes file as nested (kind, {key: value}, [children])."""
    stream = tokens(text)
    at = stream.index("Module")

    def value():
        nonlocal at
        if stream[at] == "[":
            at += 1
            items = []
            while stream[at] != "]":
                if stream[at] != ",":
                    items.append(value())
                    continue
                at += 1
            at += 1
            return items
        found = stream[at]
        at += 1
        return found[1:-1] if found.startswith('"') else found

    def block():
        nonlocal at
        kind = stream[at]
        at += 2  # the name and "{"
        keys, children = {}, []
        while stream[at] != "}":
            if stream[at] == ";":
                at += 1
            elif stream[at + 1] == ":":
                key = stream[at]
                at += 2
                keys[key] = value()
            else:
                children.append(block())
        at += 1
        return kind, keys, children

    return block()


def qmltypes(module, path):
    lines = []
    for kind, keys, children in parse(path.read_text(encoding="utf-8"))[2]:
        name = keys.get("name", "")
        exports = keys.get("exports") or []
        # What Qt itself registers (its models, its enums) is Qt's to keep.
        if kind != "Component" or not (exports or name.startswith("telemetry::")):
            continue
        label = ",".join(exports) if exports else name
        head = ["type", module, label, keys.get("accessSemantics", ""), "prototype=" + keys.get("prototype", "")]
        for flag in ("isSingleton", "isCreatable", "defaultProperty", "attachedType", "extension"):
            value = keys.get(flag)
            if flag == "isCreatable":
                if value == "false":
                    head.append("uncreatable")
            elif value == "true":
                head.append(flag)
            elif value is not None:
                head.append(flag + "=" + str(value))
        lines.append(" ".join(head))
        prefix = "member " + module + " " + label + " "
        for child_kind, child, parameters in children:
            member = child.get("name", "")
            if child_kind == "Property":
                flags = "".join(" " + word for key, word in (("isReadonly", "readonly"), ("isList", "list"),
                                                              ("isPointer", "pointer"), ("isRequired", "required"),
                                                              ("isConstant", "constant")) if child.get(key) == "true")
                lines.append(prefix + "property " + member + ": " + child.get("type", "") + flags)
            elif child_kind in ("Method", "Signal"):
                arguments = ", ".join(p[1].get("name", "") + ": " + p[1].get("type", "") for p in parameters
                                      if p[0] == "Parameter")
                result = " -> " + child["type"] if "type" in child else ""
                lines.append(prefix + child_kind.lower() + " " + member + "(" + arguments + ")" + result)
            elif child_kind == "Enum":
                lines.append(prefix + "enum " + member + (" scoped" if child.get("isScoped") == "true" else "")
                             + ": " + ", ".join(child.get("values", [])))
    return lines


def qml_lines(module, folder, qmldir):
    """The qmldir's type lines, then the root-level declarations of each public file."""
    lines, files = [], []
    for line in qmldir.read_text(encoding="utf-8").splitlines():
        found = re.fullmatch(r"((?:singleton |internal )?)(\w+)(?: \d+\.\d+)? (\S+\.(?:qml|js))", line.strip())
        if found:
            lines.append("qmldir " + module + " " + line.strip())
            if not found[1].startswith("internal"):
                files.append(found[3])
    for name in files:
        if name.endswith(".js"):
            continue
        # The file lies in the module's directory or in a topic directory under it.
        found = sorted((QML / folder).rglob(name))
        if len(found) != 1:
            # A public file that is not where this looks would drop out of the listing in silence.
            raise SystemExit(module + ": the qmldir names the public file " + name + ", and there are "
                             + str(len(found)) + " of that name under " + str(QML / folder))
        source = found[0]
        for line in source.read_text(encoding="utf-8").splitlines():
            line = line.rstrip()
            member = re.fullmatch(r"    ((?:default |readonly |required )*property [\w<>.]+ \w+)(?:\s*:.*)?", line) \
                or re.fullmatch(r"    (signal \w+(?:\([^)]*\))?)", line) \
                or re.fullmatch(r"    (function \w+\([^)]*\)(?: ?: ?[\w.<>]+)?) ?\{.*", line)
            if member:
                lines.append("qml " + module + " " + name + " " + re.sub(r"\s+", " ", member[1]))
    return lines


def serial():
    """Telemetry.Serial from its header: its qmltypes needs Qt SerialPort and COBS to build."""
    header = ROOT / "lib/qml/Telemetry/Serial/SerialLink.hpp"
    text = header.read_text(encoding="utf-8")
    lines = ["header Telemetry/Serial/SerialLink.hpp"]
    signals = False
    for line in text.splitlines():
        line = re.sub(r"\s+", " ", re.sub(r"//.*", "", line)).strip()
        if re.fullmatch(r"(?:public|private|protected)(?: Q_SLOTS)?:", line) or line == "Q_SLOTS:":
            signals = False
        if line == "Q_SIGNALS:":
            signals = True
        elif line.startswith(("Q_PROPERTY(", "Q_INVOKABLE ")) or signals and line.endswith(");"):
            lines.append("source Telemetry.Serial SerialLink " + line)
    return lines


def declarations():
    lines = []
    for name in sorted(path.name for path in (ROOT / "web").glob("*.d.ts")):
        text = re.sub(r"/\*.*?\*/", "", (ROOT / "web" / name).read_text(encoding="utf-8"), flags=re.S)
        scope = []  # the enclosing opening lines: a member is listed with the types around it
        for line in text.splitlines():
            line = re.sub(r"\s+", " ", re.sub(r"//.*", "", line)).strip()
            if not line:
                continue
            net = line.count("{") - line.count("}")
            if net < 0:
                del scope[net:]
            if re.sub(r"[}>);,\s]", "", line):
                lines.append("dts web/" + name + " " + " > ".join(scope + [line]))
            if net > 0:
                scope.extend([line] * net)
    package = json.loads((ROOT / "package.json").read_text(encoding="utf-8"))
    for name, target in package.get("exports", {}).items():
        lines.append("export " + name + " " + json.dumps(target, sort_keys=True))
    return lines


def listing(prefix):
    lines = []
    for module, folder in MODULES:
        installed = prefix / "lib/qml" / folder
        if not (installed / "qmldir").is_file():
            raise SystemExit("the installed prefix has no " + module + " (" + str(installed / "qmldir") + ")")
        lines += qml_lines(module, folder, installed / "qmldir")
        for types in sorted(installed.glob("*.qmltypes")):
            lines += qmltypes(module, types)
    lines += serial()
    headers = prefix / "include"
    lines += ["header " + path.relative_to(headers).as_posix()
              for path in sorted(headers.rglob("*")) if path.is_file()]
    lines += declarations()
    return sorted(set(lines))


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, text=True, capture_output=True)


def unfrozen(text):
    """The patterns of an api/unfrozen.txt: one a line; "#" begins a line of comment."""
    lines = (line.strip() for line in text.splitlines())
    return [line for line in lines if line and not line.startswith("#")]


def covered(lines, patterns):
    """Those of the lines that may still change."""
    return {line for line in lines if any(fnmatch.fnmatchcase(line, pattern) for pattern in patterns)}


def judge(new, base):
    """The listing with its api/unfrozen.txt, and against the base's when there is one: 0, or 1 with what is wrong."""
    path = ROOT / "api/unfrozen.txt"
    patterns = unfrozen(path.read_text(encoding="utf-8")) if path.is_file() else []
    idle = [pattern for pattern in patterns if not covered(new, [pattern])]
    if idle:
        print("api/unfrozen.txt: these patterns cover no line of the listing, correct them or take them out:")
        print("\n".join("  - " + pattern for pattern in idle))
        return 1
    loose = covered(new, patterns)
    count = str(len(new)) + " lines, " + str(len(loose)) + " of them may still change"
    if not base:
        print("api listing current, " + count + "; no base to compare with")
        return 0
    before = git("show", base + ":api/listing.txt")
    if before.returncode:
        print("the base has no api/listing.txt: nothing to compare, " + count)
        return 0
    before = before.stdout.splitlines()
    # The base's patterns say what may go, not this change's own: a change cannot loosen what it then takes.
    could = covered(before, unfrozen(git("show", base + ":api/unfrozen.txt").stdout))
    current = set(new)
    gone = [line for line in before if line not in current]
    allowed = [line for line in gone if line in could]
    removed = [line for line in gone if line not in could]
    thawed = [line for line in before if line in loose and line not in could]
    if allowed:
        print("allowed:", len(allowed), "line(s) that might still change, removed or changed against", base + ":")
        print("\n".join("  - " + line for line in allowed[:60]))
    if not removed and not thawed:
        print("api listing current, " + count + "; nothing frozen removed or changed against", base)
        return 0
    for lines, what in ((removed, "frozen line(s) removed or changed against"),
                        (thawed, "frozen line(s) that api/unfrozen.txt now covers, against")):
        if lines:
            print(len(lines), what, base + ":")
            print("\n".join("  - " + line for line in lines[:60]))
    major = lambda value: int(value.strip().split(".")[0])
    raised = major((ROOT / "VERSION").read_text(encoding="utf-8")) > major(git("show", base + ":VERSION").stdout)
    noted = NOTES in git("diff", "--name-only", base, "HEAD").stdout.splitlines()
    if raised and noted:
        print("allowed: the major version rose and " + NOTES + " changed")
        return 0
    print("not allowed: removing, changing or thawing a frozen line needs a higher major VERSION and a "
          + NOTES + " change in the same pull request")
    return 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ux-prefix", required=True, type=Path, help="the installed library (cmake --install)")
    parser.add_argument("--base", help="a ref to compare with; default: origin/$GITHUB_BASE_REF on a pull request")
    parser.add_argument("--write", action="store_true", help="write api/listing.txt instead of checking it")
    args = parser.parse_args()
    new = listing(args.ux_prefix.resolve())
    text = "\n".join(new) + "\n"
    if args.write:
        LISTING.parent.mkdir(exist_ok=True)
        LISTING.write_text(text, encoding="utf-8", newline="\n")
        print("wrote", LISTING, len(new), "lines")
        return 0
    if not LISTING.is_file() or LISTING.read_text(encoding="utf-8") != text:
        committed = LISTING.read_text(encoding="utf-8").splitlines() if LISTING.is_file() else []
        print("api/listing.txt is stale: run tools/api_listing/check.py --write --ux-prefix <prefix> and commit it")
        print("\n".join(list(difflib.unified_diff(committed, new, "committed", "regenerated", lineterm=""))[:60]))
        return 1
    base = args.base
    if not base and os.environ.get("GITHUB_EVENT_NAME") == "pull_request":
        base = "origin/" + os.environ["GITHUB_BASE_REF"]
        subprocess.run(["git", "fetch", "--no-tags", "--depth=1", "origin", os.environ["GITHUB_BASE_REF"]],
                       cwd=ROOT, check=True)
    return judge(new, base)


if __name__ == "__main__":
    sys.exit(main())
