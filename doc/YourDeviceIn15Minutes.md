# Your device in 15 minutes

A program of your own for your device: a window that connects to it, shows its values, changes them and draws them. You get a
usual Qt project of nine short files, and every line in it is yours to change. The device answers on the network or on a
serial port. There is no board yet? The installer below builds a thermostat for your computer, and the window works with that.

You need Git, Python 3.10 and Qt 6.12 with CMake 3.25, Ninja and a C++20 compiler (the Qt installer brings all three; choose
**Qt Serial Port** and **Qt Canvas Painter** there too), on Windows or Linux.

## 1. Install the libraries, once

On Windows first this, in a Command Prompt, for the whole page: the compiler, `cmake`, `ninja` and Qt have to be on `PATH`. (On Linux
they are.)

```bat
set PATH=C:\Qt\6.12.0\mingw_64\bin;C:\Qt\Tools\mingw1510_64\bin;C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;%PATH%
```

Then these. The last takes some minutes, for the libraries are built from their sources.

```sh
git clone https://github.com/shpegun60/telemetry-sdk
git -C telemetry-sdk checkout ebbf8a0c29703e42ec8d0b8ec9e473153b908c34
git clone https://github.com/shpegun60/telemetry-ux
git clone https://github.com/shpegun60/cobs
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output installed --recording-and-serial --cobs-root cobs
```

Every command on this page stands on one line and is the same in any terminal. `/path/to/Qt/6.12.0/kit` is your Qt kit:
`C:/Qt/6.12.0/mingw_64` on Windows, `/home/me/Qt/6.12.0/gcc_64` on Linux; where there is no `python` there, write `python3`. The
`checkout` line puts the SDK at the revision this UX is released with
([`release-pair.json`](../.github/release-pair.json)).

## 2. Your window, in five minutes

```sh
python telemetry-ux/tools/create_project.py --target qt-device --name Thermostat --output Thermostat --sdk-prefix installed/sdk --ux-prefix installed/ux --qt-prefix /path/to/Qt/6.12.0/kit
cd Thermostat
cmake --preset here
cmake --build --preset here
```

Now two programs, each in a terminal of its own: the thermostat, in the folder `installed`, and your window, in
`Thermostat/build`. (On Windows without the `./`. Typing `start cmd` opens a second Command Prompt that knows the `PATH` above.)

```sh
./training-device
./thermostat
```

Press **Connect**. Move the slider and look at the temperature follow; press *Warmer*. Stop the thermostat and start it again: the window says
why there is no device, and goes on by itself when it is back.

With a device of your own, type its address and port, or choose *Serial port* and its port there. The names in `Main.qml`
are the thermostat's: the window says which of them your device does not have. To see all that it has, put this panel into the
window for a while:

```qml
        EndpointTreePanel { provider: Device.provider; Layout.fillWidth: true; Layout.fillHeight: true }
```

**In Qt Creator** open `CMakeLists.txt` and choose the preset *Thermostat on this computer*.

## 3. What is in the project

| File | |
| --- | --- |
| `Device.qml` | the connection, one for the whole program: `Device` in every QML file |
| `Main.qml` | your window |
| `Heating.hpp`, `Heating.cpp` | an example of a class of your own in C++ |
| `Rules.js` | an example of logic in JavaScript |
| `main.cpp` | shows the window; one with a mistake in it shows the mistake, with its file and line |
| `CMakeLists.txt` | a usual Qt project with one line about the device |
| `CMakePresets.json` | the Debug build |
| `CMakeUserPresets.json` | where the libraries are on this computer |
| `.gitignore` | leaves the build and that last file out of git |

### A value, a write, a command

An element names what it is about, a widget uses the element:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
    TelemetryField { id: limit; session: Device; path: "room/Limit" }
    TelemetryCommand { id: restart; session: Device; path: "system/Restart" }
```

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
            Slider {
                from: limit.low ?? 0; to: limit.high ?? 1; value: limit.wanted ?? 0
                enabled: limit.writable
                onMoved: limit.write(value)
            }
            Label { text: limit.text + " " + limit.unit }
```

The device says the range and the unit; the values are read by themselves, twice a second. Show the unit beside the number: see
[by names or with types](#by-names-or-with-types). Everything an element has is in
[A device's program in QML](QmlElements.md).

### A calculation in C++

`Heating` reads the limit, adds half a degree and writes it. It asks by the same names:

[`Heating.cpp`](../examples/qt_device/Heating.cpp):

```cpp
	const auto limit = session->connection()->endpoint("room/Limit");
	limit.read<float>(this, [this, limit](const auto& now) {
		if (!now) return say(now.problem());
		limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
		});
	});
```

`problem()` says in words why something was not done: "the device does not take this value". A write that was cut off *may* have been
done, and is never repeated by itself. A name with a mistake is in the log, also when nobody looks at the answer. In QML:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
    Heating { id: heating; session: Device }
```

### A script

[`Rules.js`](../examples/qt_device/Rules.js):

```js
function mood(temperature, limit) {
    return temperature === undefined || limit === undefined ? "" : temperature < limit ? "below the limit" : "above the limit"
}
```

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
        Label { text: Rules.mood(temperature.value, limit.value) }
```

### Make it yours

How long the thermostat has been on is `system/Uptime`. An element for it, beside the others in `Main.qml`:

```qml
    TelemetryField { id: uptime; session: Device; path: "system/Uptime" }
```

and a line in the window, under the temperature:

```qml
        Label { text: "on for " + uptime.text + " " + uptime.unit }
```

Build and start it again. To connect at the start, without the button, a line in `Device.qml`:

```qml
    autoConnect: true
```

It connects where it was connected last.

**While it runs.** Qt Creator's *QML Preview*, over the Debug build that the preset makes, shows a changed number,
colour or text in the running window at once. A new element makes the window anew; the connection stays, for it is in
`Device.qml` and not in the window. A changed `.js` or C++ file wants a start.

## 4. What is ready

Each goes into `Main.qml` with a line; the ones for files are made in C++ today.

| I want | A line |
| --- | --- |
| where the device is, and a button | `TelemetryConnectionBar { session: Device }` |
| a value, a slider | `TelemetryField { session: Device; path: "room/Limit" }` |
| a button that calls the device | `TelemetryCommand`, `TelemetryService { session: Device; path: "system/Restart" }` |
| a plot of the last ten minutes | `TelemetryPlot { session: Device; paths: ["room/Temperature"] }` |
| values for hours and weeks, in a file | [`TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPlot`](QmlElements.md#recording) |
| samples of a signal, lines of a spectrum | [`TelemetryArray`, `TelemetryArrayPlot`](QmlElements.md#telemetryarray-and-telemetryarrayplot) |
| everything the device has, as a tree | `EndpointTreePanel { provider: Device.provider }` |
| all about the one chosen there, and its editor | `EndpointPanel { provider: Device.provider }` |
| a table of values, read by themselves | `WatchlistPanel { provider: Device.provider; collapsible: false }` |
| several changes, sent together | `BatchPanel { provider: Device.provider }` |

**A plot remembers ten minutes, a recording weeks.** `TelemetryPlot` keeps the last ten minutes in memory, however long
its `timeSpan`: an hour's axis shows ten minutes of it. For more, record: the file is there after a restart too.

```cmake
find_package(TelemetryUX 1.3 CONFIG COMPONENTS qml qml_serial qml_recording)
target_link_libraries(thermostat PRIVATE TelemetryUX::qml TelemetryUX::qml_serial TelemetryUX::qml_recording)
```

```qml
import Telemetry.Recording

    TelemetryRecorder { id: recorder; session: Device; file: "room.sqlite"; paths: ["room/Temperature"]; active: true }
    TelemetryHistory { id: past; recorder: recorder }
    TelemetryHistoryPlot { history: past; paths: ["room/Temperature"] }
```

## 5. What a person at the window sees

| | The bar says | The values |
| --- | --- | --- |
| nobody answers | why, "Connection refused" for one, and "Trying again…" until it does | the last ones stay, and nothing can be changed |
| another program has the device | "Another program is using this device, it seems", and what to do | the same: a device talks with one program at a time |
| the port is gone | "The computer does not list this port now" | the same |
| connected | "Connected to Thermostat" | as they are read |
| connected, and a name is not there | under it, "This device has no room/Limit" | nothing new comes for that one, the others go on |

Nothing is written while the device is away, and nothing is sent later: a control that cannot act is grey. There are no
passwords: whoever sits at the window may do what the window offers. A program without `allowChanges: true` in `Device.qml` only
shows.

## By names or with types

This project asks the device **by names**. It connects to every device and every firmware, and says which names one does not have. So
it suits a program for other people, or for devices with different firmware.

One thing it cannot tell: that a value means something else now. When a new firmware gives `room/Limit` in K where it was in °C, the 25 in
your code becomes 25 K. So show the unit beside the number, as `Main.qml` does.

**With types**, made from the device's own description, the compiler finds a wrong name, and the program refuses another firmware
altogether: right for your own bench, wrong for a program you hand out. They are coming to this project; until then the SDK makes
typed clients for C++ ([its generator](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/codegen/CodeGenerator.md)). Begin by names: nothing you write
now is lost.

## Give the program to others

Build a Release beside the Debug one, and gather what it needs. On Windows:

```bat
cmake --preset here -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
mkdir build-release\give
copy build-release\thermostat.exe build-release\give
windeployqt --qmldir . --qmlimport ../installed/ux/lib/qml build-release\give\thermostat.exe
```

The folder `build-release\give` holds everything: about 140 MB, and a double click on `thermostat.exe` starts it on a computer with no Qt.

**The licence.** Qt Canvas Painter, which draws the plot's curves, is under the GPL, version 3, or a licence bought from Qt
([its page](https://doc.qt.io/qt-6/qtcanvaspainter-index.html)), and every program over these libraries carries it. Inside your own firm
you may use such a program as it is. Given to others it is open under the GPL, or Qt is bought, or the libraries are built without that
module (`install_packages.py ... --without-canvas-painter`), and the processor draws the curves. The other parts of Qt used here
are under the LGPL or a bought licence; what that asks of you is [Qt's to explain](https://doc.qt.io/qt-6/licensing.html).

## Git, and a colleague

Everything goes into git but the build and `CMakeUserPresets.json`, which `.gitignore` leaves out. `CMakeLists.txt` says which version of UX
the project needs. A colleague installs the libraries as in step 1 and makes that one file, with the folders of their computer:

```json
{
  "version": 6,
  "configurePresets": [
    { "name": "here", "inherits": "debug",
      "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/libraries/sdk;C:/libraries/ux;C:/Qt/6.12.0/mingw_64" } }
  ],
  "buildPresets": [ { "name": "here", "configurePreset": "here" } ]
}
```

## A second device

A second file like `Device.qml`, `Hall.qml`, named in the same line of `CMakeLists.txt`, and a bar of its own that remembers under a
name of its own:

```cmake
telemetry_program(thermostat CONNECTION Device.qml Hall.qml)
```

```qml
        TelemetryConnectionBar { session: Hall; category: "Hall" }
```

## The device's side

The thermostat is two files, [`Device.hpp`](../examples/training_device/Device.hpp) and [`device.cpp`](../examples/training_device/device.cpp): its
data, its rules, and the names it serves them under. `Device.hpp` goes into a firmware as it is.
[How it is written](../examples/training_device/README.md).

## When something does not work

| You see | Do |
| --- | --- |
| "Telemetry UX 1.3 or newer was not found" | `cmake --preset here`: the preset names the folders. After moving them, write the new ones into `CMakeUserPresets.json` |
| "`Device.qml` says `pragma Singleton`, and Qt has to be told so too" | name the file in the line `telemetry_program(... CONNECTION ...)` and not in `QML_FILES` |
| a window with a file and a line | that is the mistake; the same is in the log |
| "cannot open output file thermostat.exe: Permission denied" | close the program, then build |
| on Windows, a message that `Qt6Core.dll` was not found | the kit's `bin` is not on `PATH` in this terminal |
| "the folder has letters other than plain Latin" | Qt's own tool does not find such a folder on Windows: choose another, a space is fine |

Further: [everything a program declares](QmlElements.md), [the panels](../lib/qml/Telemetry/UX/README.md),
[other starting points](ProjectStarter.md).
