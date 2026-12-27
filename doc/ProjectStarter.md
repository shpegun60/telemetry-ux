# Create your own application

Create a complete application from the maintained examples, then edit your own
Model and window. This optional host tool copies a small allowlist of application
templates; it does not generate DTOs or introduce another code generator.
The Qt targets require CMake 3.25+, Ninja and a matching C++20 Qt 6.12+ kit with the
Qt Canvas Painter add-on, or a UX [built without it](YourDeviceIn15Minutes.md#given-to-others).

## A program of your own for your device

The one to start from: a window that connects to the device over the network or a serial port, shows
its values, changes them and draws them, with a class of your own in C++ and a script in it. [Your device in 15
minutes](YourDeviceIn15Minutes.md) goes through it, from installing the packages on.

```sh
python -B tools/create_project.py --target qt-device --name MyDevice --output /projects/MyDevice \
  --sdk-prefix /installed/sdk --ux-prefix /installed/ux --qt-prefix /installed/qt
cd /projects/MyDevice
cmake --preset here
cmake --build --preset here
```

Then run `build/mydevice` (`.exe` on Windows). The project holds the files of
[the template](../examples/qt_device/README.md) and no other; the folders of this computer stand in
`CMakeUserPresets.json`, which its `.gitignore` leaves out of git. The SDK needs `qt_connection` and
`qt_serial_transport`, UX `TELEMETRY_UX_BUILD_SERIAL=ON`: what the [archive of a release](YourDeviceIn15Minutes.md#the-archive) installs, and `tools/install_packages.py` with
`--recording-and-serial`. Until there is a board, connect to
[the training device](../examples/training_device/README.md).

Refused in words, before anything is written: a name that CMake or Qt has already, a UX without the serial port, and
on Windows a folder with letters other than plain Latin, which Qt's own tool does not find. The new folder may be there already when it
is empty. **It is whole or not there:** the files are written beside it and moved into place at the end, and when that fails, on a full
disk for one, nothing of them is left.

### Made for your own device

**New, and all of it may still change:** the options, the answers and the files. With the file `descriptor.bin`, in which a device
describes itself, the window has your device's values in it from the start, each with what fits it. [How to get that
file](YourDeviceIn15Minutes.md#by-hand-always).

```sh
python -B tools/create_project.py --target qt-device --name MotorDrive --output /projects/MotorDrive --libraries /installed \
  --description descriptor.bin --device-name "Motor drive" --serial-port COM6 --allow-writing \
  --fields motor/Speed motor/Target motor/Mode motor/Enabled motor/Temperature --plot motor/Speed motor/Target
```

The same line with `--plan` says what would be made and everything that stands in the way, and writes nothing.

| Option | |
| --- | --- |
| `--libraries FOLDER` | what [`Install.bat` or `install.sh` of the archive](YourDeviceIn15Minutes.md#the-archive) made, `C:/Telemetry` for one, or `tools/install_packages.py --output FOLDER`; in the place of the three prefixes. Its `installed.json` says with which Qt; `--qt-prefix` beside it names another |
| `--description FILE` | the device's `descriptor.bin`. Without it, and with any other of these options, the program is for [the training thermostat](../examples/training_device/README.md) |
| `--device-name NAME` | what the device calls itself. The file does not say it; an `identity.bin` beside it does |
| `--fields PATH...` | these get a place of their own, in this order, 12 at most. None: the window shows all the device has, as a tree |
| `--list PATH...` | these get a line in a list beside the plot, to read |
| `--plot PATH...` | these get a curve, 16 at most. Without the option it is the numbers in the unit of the first; `--plot` with nothing after it is none |
| `--allow-writing` | what can be written gets a control. Without it the program changes nothing: `allowChanges: false` |
| `--connection network serial` | what the bar in the window offers: one or both. Both without it. The program begins with the one that is filled in, and of two with the one named first |
| `--address`, `--port`, `--serial-port`, `--baud` | what is filled in |
| `--only-this-firmware` | the description goes into `device/descriptor.bin`: the program [refuses any other firmware](YourDeviceIn15Minutes.md#any-firmware-or-only-one) |
| `--examples` | `Calculation` in C++ and `Rules.js`, which use Fields of this device. Without writing they only read |
| `--plan` | says all of it and writes nothing |
| `--here FOLDER` | no new program: `CMakeUserPresets.json`, with the folders of this computer, for one that came without it, from git for example. It needs `--libraries` or the three prefixes, and touches no other file |

**What a Field becomes.** Units and ranges are not written into the program: it asks the device each time. The names of a list are.
A value of a struct goes by its path, `pid/Config.kp`; the struct's own path stands for each of its values.

<!-- becomes -->

| `becomes` | |
| --- | --- |
| `number` | a number to read, large, with its unit. It has the digits that its step calls for, or a two hundredth of its range; without either four in all |
| `slider` | a number that can be written, with a range. The device gets the value when the slider is let go. `step` is the device's own, or a two hundredth of the range at most |
| `entry` | a number that can be written, without a range: typed in, sent by Enter |
| `check` | true or false that can be written |
| `list` | names, one of which can be chosen |
| `word` | true or false, or a name, to read |
| `line` | in the list beside the plot |
| `curve` | only on the plot |
| `nothing` | not taken. `why` says it: `array`, with `count`, how many numbers; `absent`, the device has no such thing; `command`, `service`: it is called and not read |

**The files are yours**, and no other tool changes them later. `Main.qml` has the Fields on top, then the window: the bar, the numbers, the
controls, the plot. The name of a Field in it is the last part of its path; `enabled`, `text` and other words of QML get `Field` after
them, and two that end alike the group in front.

**The window is never smaller than what is in it,** and as wide as it opens, 900 pixels, it fits a screen of 768. Where many Fields would make it
higher than 700 with the log open, the log at its bottom is folded, `folded: true`: one line stays, with the last event or an error nobody has looked at, and a click opens it. In a
narrower window everything stands under each other, and that takes more height: at 480 pixels up to some 900 for twelve Fields.

### For a program that calls it

`--json` answers with one object on the standard output, `{"state": ..., "facts": {...}, "detail": ...}`, and with 0 when the project
was made or the plan has nothing in its way, else 1. `detail` is the words for a person. **The names stay as long as they can, and
may still change**; more may come.

| `state` | `facts` | for example |
| --- | --- | --- |
| `already-there` | `folder`: it has a `CMakeUserPresets.json` (`--here`), which stays as it is | `{"folder": "C:/Projects/Pump"}` |
| `bad-name` | `name`; `why`: `empty`, `digit` (begins with one), `letters`, `long`, `windows` (a name of its devices); `propose`: another | `{"name": "2motor", "why": "digit", "propose": "Motor2"}` |
| `name-taken` | `name`; `by`: `cmake`, `qt`, `telemetry`; `propose` | `{"name": "Test", "by": "cmake", "propose": "TestPanel"}` |
| `folder-there` | `folder`; `count`: how many files are in it, 1000 for that many or more; `program`: whether it is a Qt program with Telemetry; `propose`: a name that is free beside it | `{"folder": "C:/Projects/Pump", "count": 14, "program": true, "propose": "Pump2"}` |
| `folder-letters` | `part`: the one that Qt's tool does not find; `propose`: a folder for programs | `{"part": "\u041f\u0440\u043e\u0454\u043a\u0442\u0438", "propose": "C:/Projects"}` |
| `not-permitted` | `folder`: no file may be made in it; `left`, when it was tried: what could not be taken away again, `[]` for nothing | `{"folder": "C:/Program Files"}` |
| `disk-full` | `disk`, `need` and `free` in bytes; `folder` and `left`, when it was tried | `{"disk": "C:", "need": 9120, "free": 100}` |
| `not-a-description` | `file`; `why`: `not-one`, `damaged`, `newer`, `older` (than this program reads), `unread` | `{"file": "C:/Users/me/notes.txt", "why": "not-one"}` |
| `no-such-field` | `paths`: all that the device does not have or that is called and not read | `{"paths": ["motor/Sped"]}` |
| `too-many-fields` | `option`: `--fields` or `--plot`; `count`; `most` | `{"option": "--fields", "count": 13, "most": 12}` |
| `no-library` | `library`: `Telemetry`, `TelemetryUX`, `Qt6`, `Qt6SerialPort`, `Qt6CanvasPainter`, `telemetry_codegen`; `folder`: where it is not, empty when nobody said where | `{"library": "Qt6SerialPort", "folder": "C:/Qt/6.12.0/mingw_64"}` |
| `library-older` | `library`, `folder`; `found`, empty when it does not say; `needed` | `{"library": "TelemetryUX", "folder": "C:/libraries/ux", "found": "1.4.0", "needed": "1.8"}` |
| `library-without-serial` | `folder` | `{"folder": "C:/libraries/ux/lib/cmake/TelemetryUX"}` |
| `not-a-program` | `folder`: it has no CMakeLists.txt (`--here`) | `{"folder": "C:/Projects/Notes"}` |
| `failed` | `folder`; `reason`: the system's words; `left` | `{"folder": "C:/Projects/Pump", "reason": "Input/output error", "left": []}` |
| `refused` | none: an option is missing, unknown or contradicts another, or a path is not taken | `{}` |

**A plan** is `ready` whatever stands in the way: `problems` has all of that at once, each a state of the table with its facts and
`detail`, and is empty when nothing does. A name that is not possible hides what is in the folder, which is called like it. A Field that the
device does not have is a problem and a row of `fields` too, so whoever asks can leave it out and ask again.

<!-- ready -->
```json
{ "state": "ready",
  "facts": {
    "target": "qt-device", "name": "MotorDrive", "folder": "C:/Projects/MotorDrive",
    "files": [".gitignore", "CMakeLists.txt", "CMakePresets.json", "CMakeUserPresets.json", "Device.qml", "Main.qml", "main.cpp"],
    "fields": [
      { "path": "motor/Speed", "becomes": "number", "unit": "rpm", "plot": true },
      { "path": "motor/Target", "becomes": "slider", "unit": "rpm", "low": 0, "high": 3000, "step": 10, "plot": true },
      { "path": "motor/Mode", "becomes": "list", "names": ["Off", "Speed", "Torque"], "plot": false },
      { "path": "signals/Samples", "becomes": "nothing", "why": "array", "count": 128 } ],
    "commands": 2, "services": 0, "inCpp": { "signals": "signals_" }, "examples": false,
    "libraries": { "folder": "C:/libraries", "sdk": "1.4.0", "ux": "1.10.0", "qt": "6.12.0", "qtFolder": "C:/Qt/6.12.0/mingw_64",
                   "serial": true, "canvasPainter": true },
    "command": ["create_project.py", "--target", "qt-device", "..."],
    "problems": [ { "state": "folder-letters", "part": "\u041f\u0440\u043e\u0454\u043a\u0442\u0438", "propose": "C:/Projects", "detail": "..." } ] },
  "detail": "..." }
```

`folder` is there once `--output` was given, `libraries` once a folder of them was. `name` is the one given, or what the device's name gives: a caller
that has none yet asks without `--name` and `--output`. `commands` and `services` are how many the window has no button for. `inCpp`: the names that [C++
with types](YourDeviceIn15Minutes.md#any-firmware-or-only-one) writes otherwise. `examples`: whether there are any; a device without a number has none.
`command` is the same by hand, one word after another. The curves have the plot's colours in the order of `--plot`, or of `fields` where that was left
out. The template alone, without any of the options above, has no `fields` and what belongs to them.

**What was made** has the same facts without `problems`:

<!-- created -->
```json
{ "state": "created",
  "facts": {
    "target": "qt-device", "name": "MotorDrive", "folder": "C:/Projects/MotorDrive", "files": ["..."],
    "fields": [], "commands": 2, "services": 0, "inCpp": {}, "examples": false, "libraries": {},
    "command": ["create_project.py", "..."] },
  "detail": "..." }
```

Making stops at anything in the way. Its answer is the first of the problems with its facts, and `problems` has all of them. `--here` answers
the same way, about `CMakeUserPresets.json` alone: `folder`, `files`, `libraries`, `command`, `preset` (`here`, or another where the program
has one of that name) and `leftOutOfGit`, whether its `.gitignore` names the file. Where `CMakePresets.json` has no preset `debug`, the file says the generator, the
build folder and the build type itself.

**To carry it along** a program takes `tools/create_project.py`, `tools/device_program.py`, `examples/qt_device`,
`examples/training_device/descriptor.bin`, and `tools/telemetry_codegen` of the SDK into the same `tools`. Python 3.10 runs it, with nothing
else installed. Without a `telemetry_codegen` beside it, it takes the one of the installed SDK.

## Qt Creator: connect to a device

```sh
python -B tools/create_project.py --target qt-connection --name MyDevice --output /projects/MyConnectedDevice \
  --sdk-prefix /installed/sdk --ux-prefix /installed/ux --qt-prefix /installed/qt
cd /projects/MyConnectedDevice
cmake --preset local
cmake --build --preset local
```

Open `CMakeLists.txt` in Qt Creator with the matching Qt 6.12+ C++20 kit, or run
`telemetry-qt-connection` (`.exe` on Windows) from the build directory. SDK and UX
must include their optional `qt_connection` components; UX is configured with
`TELEMETRY_UX_BUILD_QT_CONNECTION=ON`. Omitting the three prefix arguments creates
the same editable project without a machine-specific preset.

Enter the matching device's host/port and press Connect. For an existing local
Inspector installation, `telemetry-inspector-qml --serve-demo 5577` starts its
read-only reference device. The creator does not install a server or firmware.

The three copied public application files create one `ConnectionSession`, one
`QtConnectionBinding` and two independent providers. The SDK owns connection,
Descriptor indexing, progress, native buffers and the one FIFO; your application
composes two ready Configurators with independent navigation in `Main.qml`. Another panel
requires another `presentation.createProvider()`, not another client or pump.
No generated DTO or private Inspector source is copied.

This target selects the documented exclusive Resource-bootstrap/Encoded TCP
reference profile. It does not connect to arbitrary TCP or infer authentication
or remote recovery from an address. Use a matching trusted server; transport
security and firmware networking are application responsibilities. A fresh full
bootstrap from the same peer proves supersession only under that server contract.
Disconnect preserves terminal operation facts, reconnect is explicit, and no
uncertain mutation is replayed. Providers can be removed independently of their
shared connection. See the generated README and the
[owned connection example](../examples/qt_connection/README.md) for lifecycle and
explicit host/panel mutation policy.

## Qt Creator: local Model

```sh
python -B tools/create_project.py --target dynamic-qml --name MyDevice --output /projects/MyDevice
```

Open the new `CMakeLists.txt` in Qt Creator and select your matching C++20 Qt 6.12+
kit. Set this project's `CMAKE_PREFIX_PATH`, in its CMake settings and not in the
computer's environment, to installed matching Telemetry SDK, UX and Qt prefixes. The SDK needs `core`, `workbench`, `encoded_backend`, `encoded_server`;
install UX with `TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR=ON`.

To record those local paths in a ready CMake preset, supply them at creation:

```sh
python -B tools/create_project.py --target dynamic-qml --name MyDevice --output /projects/MyDevice \
  --sdk-prefix /installed/sdk --ux-prefix /installed/ux --qt-prefix /installed/qt
cd /projects/MyDevice
cmake --preset local
cmake --build --preset local
```

Run `telemetry_dynamic_example` (`.exe` on Windows). It shows two independent
panels over one local native Encoded owner and FIFO. Refresh, opt in to changes,
Edit and Apply. The value comes from separate actual readback; the sibling must
Refresh explicitly. Change `Device.hpp` and `Main.qml` for your application.
For an external connection retain your existing transport/Workbench owner;
panels do not open another connection. The generated README and lifecycle
comments explain the owner loop and retirement boundary.

## Browser application

```sh
python -B tools/create_project.py --target web-device --name MyDevice --output /projects/MyWebDevice \
  --sdk-prefix /installed/sdk --sdk-package /packages/telemetry-sdk-1.4.0.tgz \
  --ux-package /packages/telemetry-ux-1.10.0.tgz
cd /projects/MyWebDevice
python -B prepare.py
python -B serve.py
```

The first command creates application sources only. Preparation needs the usual
C++20, CMake 3.21+, Ninja, Node/npm and Python tools; the SDK prefix needs `core`,
`encoded_server`, `batch_server`. Run `serve.py` with a Python environment that
contains `websockets==15.0.1`. Its localhost address is printed at startup.
The generated README gives tool overrides. The project requires no generator.

Change `examples/web_device_starter/native/Device.hpp` for your Model and its
`index.html` / `DeviceApp.js` for the page. Build/package/generated output goes
to a fresh sibling `<project-directory>-prepared`, separately from your sources.
The supplied browser drives FieldRead, normalized Write/readback, Command and
Service through one Session. Explicit reconnect never replays an uncertain
operation. The shared HTTP/WebSocket reference is copied locally; the generated
project no longer needs the producer checkout.

This is a localhost host starter, not an STM32 HTTP/WebSocket implementation or
a production access policy. Adapting a real server requires its own connection,
session/bootstrap and remote-retirement contract. No universal transport or
exactly-once execution guarantee is inferred from a URL.

## Output and input contract

`--output` must not exist; `qt-device` takes an empty directory, the others do not. Parent traversal,
symlink/reparse ancestors, case aliases, ambiguous path names, invalid project
names and overlapping producer/installed paths are refused before creation.
Names are bounded ASCII identifiers, not CMake or HTML fragments. If local target
paths are supplied, provide the whole matching set; otherwise the generated
README explains how to supply them later. Package identities and required CMake
package files are checked before the destination is created; the subsequent
consumer build validates actual toolchain/ABI compatibility. Matching development
version labels alone are not a substitute for an accepted SDK/UX source pair.

The tool never deletes or overwrites existing application files. It prepares all
destination bytes before creating directories. An unexpected filesystem write
failure may leave an incomplete fresh directory for inspection, which is not removed
automatically; of a `qt-device` project nothing is left. Use a filesystem whose paths remain under your
control during creation.

`project-manifest.json` records template hashes and initial file hashes. Repeating
the same target/name/options produces identical project bytes. Your application
directory belongs to you: upgrades create another fresh project for comparison,
and generated DTO output remains separate. Installed packages and build/runtime
dependencies are still required; no SDK source or private Inspector file is copied.

[Project qualification](../tests/project_starter/README.md) builds the generated
applications after hiding their producer templates, executes the local Model
panels, builds the connected-device consumer from installed packages, and
exercises the real browser journey rather than only comparing copied files.
