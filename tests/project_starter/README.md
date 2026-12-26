# Complete project creation

The dependency-free controls qualify deterministic creation, initial manifests,
fresh-output refusal, name/path validation, case aliases, real Windows junctions
or Linux symlinks, package identity and unchanged source inputs:

```sh
python -B tests/project_starter/run.py --output /external/starter-controls
```

For the installed QML consumer add `--sdk-prefix`, `--ux-prefix`, `--qt-prefix`
and the matching `--cmake`, `--ninja`, `--cxx` tools. The test generates a complete
application, hides its producer template directory, builds through its generated
CMake preset and executes both actual QML panels. It requires two successful
reads through the one native client and zero QML warnings.
Use `--sanitize` with ASan/UBSan-instrumented installed archives. The copied
QML example uses offscreen Qt and disables leak checking for its global platform
caches; the maintained provider suite owns the separate lifetime/leak controls.

[`device.py`](device.py) holds what the creator says of a program for a device of one's own, without building one: every state of `STATES` is
brought about at least once and held to the table in [doc/ProjectStarter.md](../../doc/ProjectStarter.md#for-a-program-that-calls-it), facts and
example; a plan writes nothing and is what is made then; the disk fails at each file and each move in turn, and nothing is left, or the
answer names it; folders that are empty, full, typed in capitals, with other letters, without permission; `--here`; how a Field is called
and what it becomes. It reads [`device.bin`](device.bin), the description of the device in
[`tests/qt_device/made`](../qt_device/made/Kinds.hpp), with the `telemetry_codegen` that an SDK with `qt_connection` in `--sdk-prefix` has, or a checkout of the SDK beside this one; without
either it is left out, which `--qt-connection` does not allow.

The controls also create the `qt-connection` target twice, verify its manifests
and exact three-source-file allowlist, and refuse an existing destination,
invalid name, partial prefixes and npm-only options. Add `--qt-connection` with
the same three prefixes to build its actual generated executable after hiding
the producer templates. Both installed packages must include `qt_connection`;
the generated configure/build uses only installed headers, modules and libraries.
Compiler commands are checked for accidental producer or SDK/UX source paths.
This creator suite records that connected-device build as `runtime: false`:
actual loopback TCP, two-panel QML and lifecycle are qualified separately by
the [owned Qt connection suite](../qt_connection/README.md). It does not claim
that copying a project establishes a connection to a physical device.

`--qt-connection` builds the `qt-device` target too, by its two presets and in a
folder with a space, and starts it: it must stay, without a word in the log. Its
window is worked by the [starter's own suite](../qt_device/README.md). The UX prefix
then needs the serial port as well. The controls without a package hold the rest of that target:
exactly the files of the template and no creator metadata, the name asked for in every place, the paths of
this computer in `CMakeUserPresets.json` alone, and what is refused in words: a name that CMake or Qt has, a
folder with letters other than plain Latin (Windows), a UX without the serial port or without `telemetry_program()`. With `--json`
the same refusals are states by name with their facts.

For the complete Web consumer also add `--sdk-package`, `--ux-package`, `--node`,
optional `--npm-cli`, and `--browser-python` with the existing pinned Playwright,
Chromium and websockets dependencies. The generated root prepare wrapper builds
the native dispatcher and installs packages. The maintained real browser journey
then checks discovery, exact U64, normalized Write/readback, Command, Service,
Watchlist, mixed Batch, lost acknowledgement, explicit reconnect and no replay
against generated paths. Preparation uses the default Dynamic mode with no
generator and `--export-web cpp`. The creator must copy the maintained exporter
and local favicon; its producer templates are hidden before preparation. The
browser serves a relocated `www/` bundle, and an independent C++17 consumer
compares every generated asset path, MIME type, length and byte with its manifest.
An application-owned JSON file is exported and fetched without changing the
starter. Invalid extra paths, duplicate names, managed names and case-folded
file/directory conflicts in both orders fail before output creation or a build.
The same `--sanitize` option instruments the native Web peer and keeps its leak
checking enabled; there is no Qt platform in that native peer.

No producer templates, application files or user directories are removed by the
test. Only its own fresh external producer fixture is renamed to prove generated
applications do not depend on a source checkout. Omitting integration options
runs only the dependency-free controls; the receipt states actual coverage.
All summaries and logs stay in the explicit external output directory.
