# Your device in 15 minutes

A program of your own for your device: a window that connects to it, shows its values, changes them and draws them. You get a
usual Qt project of nine short files, and every line in it is yours to change. The device answers on the network or on a
serial port. There is no board yet? The installer below builds a thermostat for your computer, and the window works with that.
Or [join the libraries to a project of your own](#join-it-to-a-project-of-your-own): a few lines.

You need Git, Python 3.10 and Qt 6.12 with CMake 3.25, Ninja and a C++20 compiler (the Qt installer brings all three; choose
**Qt Serial Port** and **Qt Canvas Painter** there too; [without the second](#given-to-others) works as well), on Windows or Linux.

## 1. Install the libraries, once

On Windows first this, in a Command Prompt, for the whole page: the compiler, `cmake`, `ninja` and Qt have to be on `PATH`. (On Linux
they are.)

```bat
set PATH=C:\Qt\6.12.0\mingw_64\bin;C:\Qt\Tools\mingw1510_64\bin;C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;%PATH%
```

Then these. The last takes some minutes, for the libraries are built from their sources.

```sh
git clone https://github.com/shpegun60/telemetry-sdk
git -C telemetry-sdk checkout d7e00e192351c2b4743e94a1c1ab50f4e025bed6
git clone https://github.com/shpegun60/telemetry-ux
git clone https://github.com/shpegun60/cobs
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output installed --recording-and-serial --cobs-root cobs
```

Every command on this page stands on one line and is the same in any terminal. `/path/to/Qt/6.12.0/kit` is your Qt kit:
`C:/Qt/6.12.0/mingw_64` on Windows, `/home/me/Qt/6.12.0/gcc_64` on Linux; where there is no `python` there, write `python3`. The
`checkout` line puts the SDK at the revision this UX is released with
([`release-pair.json`](../.github/release-pair.json)).

**Where things live.** The libraries are once on the computer, in the folder `installed`; put it where it can stay. A project is a
handful of small files that point to them. It lives in a folder or a repository of your own, never inside `telemetry-ux`: that
one and `telemetry-sdk` are there to install from.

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
                enabled: limit.writable && limit.value !== undefined
                onMoved: { last = limit; limit.write(value) }
            }
            Label { text: limit.text + " " + limit.unit }
```

The device says the range and the unit; the values are read by themselves, twice a second. `last` is a property of the window: the
line under the buttons says what became of the thing used last. Show the unit beside the number: see
[by names or with types](#by-names-or-with-types). Everything an element has is in
[A device's program in QML](QmlElements.md).

### A calculation in C++

`Heating` reads the limit, adds half a degree and writes it. It asks by the same names:

[`Heating.cpp`](../examples/qt_device/Heating.cpp):

```cpp
	// connection() goes past allowChanges, which the elements in QML ask by themselves: ask it here.
	if (!session->allowChanges()) return say("This program does not change the device.");
	say({}); // what was said of the time before
	const auto limit = session->connection()->endpoint("room/Limit");
	limit.read<float>(this, [this, limit](const auto& now) {
		if (!now) return say(now.problem());
		limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
			// The log hears of the elements by itself, and of this from here.
			if (answer) session->log()->add("Half a degree more", "Heating");
			else session->log()->error(answer.problem(), "Heating");
		});
	});
```

**The first line belongs into every function that writes or calls.** `allowChanges` in `Device.qml` is the program's word whether it may
change the device. The elements and the panels ask it by themselves; `connection()` is the bare connection and does not.

`problem()` says in words why something was not done: "the device does not take this value". A write that was cut off *may* have been
done, and is never repeated by itself. A name with a mistake is in the program's output (*Application Output* of Qt Creator), also when nobody looks
at the answer. In QML:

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

### What happened

`Device` keeps a log by itself: the connection, every write and every call, and why one was refused. The panel at the bottom of the window
shows it. Type into its filter what you look for, `refused` or `13:12`; `folded: true` makes it one line.

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
        TelemetryLogPanel { log: Device.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
```

Your own lines go there too: `Device.log.add("Started by hand")` in QML and in `Rules.js`, and in C++ as in
[`Heating`](#a-calculation-in-c). `add`, `warning` and `error` say how bad it is.

**An alarm** says what is wrong as long as it is, and since when. In `Main.qml`, beside the elements:

```qml
    TelemetryProblem {
        log: Device.log; severity: Telemetry.Error; source: "Room"
        when: temperature.value > 28
        text: "Too hot: " + temperature.text + " " + temperature.unit
        fixText: "Lower the limit"; onFix: limit.write(20) // runs when it is pressed, not before
    }
```

and a button that counts what is wrong, in the bar on top, in the place of its line:

```qml
        TelemetryConnectionBar {
            session: Device; Layout.fillWidth: true; links: [SerialLink {}]
            TelemetryProblemsButton { log: Device.log }
        }
```

A press on it shows the list, with *Lower the limit* on the line. More: [the log, and what is wrong now](QmlElements.md#the-log-and-what-is-wrong-now).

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
| what happened, with the reasons | `TelemetryLogPanel { log: Device.log }` |
| what is wrong now, with a count | `TelemetryProblemsButton { log: Device.log }`, or the list: `TelemetryProblemsPanel { log: Device.log }` |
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
find_package(TelemetryUX 1.5 CONFIG COMPONENTS qml qml_serial qml_recording)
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
shows: its controls are grey, and its C++ asks before it writes, as [`Heating`](#a-calculation-in-c) does.

## Join it to a project of your own

Nothing of the project above is a requirement. `telemetry_program()`, `Device.qml` and `showWindow()` are there to save lines; a program
without them works the same. First say, once for this computer, where the libraries are, and no project has to:

```bat
setx CMAKE_PREFIX_PATH "C:\libraries\sdk;C:\libraries\ux"
```

(On Linux, in `~/.profile`: `export CMAKE_PREFIX_PATH=/home/me/libraries/sdk:/home/me/libraries/ux`.) Qt Creator knows it when it is
started again.

### A new project from Qt Creator

*File > New Project > Qt Quick Application*, called `MyWindow` here. In `CMakeLists.txt`, after the line `find_package(Qt6 ...)`:

```cmake
find_package(TelemetryUX 1.5 CONFIG REQUIRED COMPONENTS qml_serial)
```

and at its end:

```cmake
target_link_libraries(appMyWindow PRIVATE TelemetryUX::qml_serial)
```

(`qml_serial` is the network and the serial port. `qml` in both places is the network alone.) In `main.cpp` the style, before the line
`QQmlApplicationEngine engine;`:

```cpp
    QQuickStyle::setStyle("TelemetryDark");
```

with `#include <QQuickStyle>` on top. In `Main.qml` one more import, and inside the window the connection, a value and a line that shows it:

```qml
import Telemetry
```

```qml
    TelemetrySession {
        id: device
        host: "127.0.0.1"; port: 5577
        autoConnect: true
        reconnectInterval: 2000
    }
    TelemetryField { id: temperature; session: device; path: "room/Temperature" }
    footer: Label { padding: 8; text: device.connected ? temperature.text + " " + temperature.unit : device.problem }
```

Over a serial port this stands in the place of the line with `host`, and `import Telemetry.Serial` beside the other import:

```qml
        link: SerialLink { portName: "COM6"; baudRate: 115200 }
```

That is all: no path to QML files, no plugin to copy, nothing to register. (So that Qt Creator's editor knows the types too, add
`IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}"` to `qt_add_qml_module()`.) To give it to others,
[as above](#given-to-others).

### A project that is there already

The same lines. It needs Qt 6.12. C++20 comes with the library, also when the project says `CMAKE_CXX_STANDARD 17`. A program with a
style of its own leaves the line with `setStyle` out: the elements work in every style, the panels were only designed in this one.

### The libraries inside your repository

As submodules they are built with your program, at the revision your repository names, and nothing is installed:

```sh
git submodule add https://github.com/shpegun60/telemetry-sdk third-party/telemetry-sdk
git submodule add https://github.com/shpegun60/telemetry-ux third-party/telemetry-ux
git submodule add https://github.com/shpegun60/cobs third-party/cobs
```

Put `telemetry-sdk` at the revision of step 1. In `CMakeLists.txt` this stands in the place of the line `find_package(TelemetryUX ...)`; the rest is
as before:

```cmake
set(TELEMETRY_COMPONENTS qt_connection qt_serial_transport)
set(TELEMETRY_UX_BUILD_SERIAL ON)
set(COBS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third-party/cobs")
add_subdirectory(third-party/telemetry-sdk)
add_subdirectory(third-party/telemetry-ux)
```

Without a serial port: `set(TELEMETRY_COMPONENTS qt_connection)`, `set(TELEMETRY_UX_BUILD_QT_CONNECTION ON)`, no `cobs`, and `qml` for
`qml_serial`.

### A program without QML

A window of Qt Widgets, or none at all, needs the SDK alone. *Qt Widgets Application* of Qt Creator, called `MyWidgets`; in
`CMakeLists.txt` after `find_package(Qt6 ...)`, and at its end:

```cmake
find_package(Telemetry 1.3 CONFIG REQUIRED COMPONENTS qt_connection)
```

```cmake
target_link_libraries(MyWidgets PRIVATE Telemetry::qt_connection)
```

In `mainwindow.h`, after `#include <QMainWindow>`, and after `Ui::MainWindow *ui;`:

```cpp
#include <integration/qt/ConnectionSession.hpp>
```

```cpp
    telemetry::integration::qt::ConnectionSession device;
```

In `mainwindow.cpp`, at the end of the constructor, with `#include <QLabel>` and `#include <QTimer>` on top:

```cpp
    auto *temperature = new QLabel(this);
    setCentralWidget(temperature);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, temperature] {
        if (!device.ready() && !device.connecting())
            device.connectTcpReference("127.0.0.1", 5577);
        device.endpoint("room/Temperature").read<double>(this, [temperature](const auto &now) {
            temperature->setText(now ? QString::number(now.value(), 'f', 1) : now.problem());
        });
    });
    timer->start(500);
```

Over a serial port, with the component and the target `qt_serial_transport` beside `qt_connection` and
`#include <integration/qt/SerialTransport.hpp>`, this stands in the place of the line with `connectTcpReference`:

```cpp
        {
            auto serial = std::make_unique<telemetry::integration::qt::SerialTransport>();
            serial->setTarget("COM6", 115200);
            device.connectTransport(std::move(serial));
        }
```

Reading, writing and calling by names in C++ is told whole in the SDK's
[Values by name in a Qt program](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/QtByName.md).

## By hand, always

No window is the only way to any of this.

| What | By hand |
| --- | --- |
| a project | `tools/create_project.py`, or [a new one of Qt Creator's](#a-new-project-from-qt-creator) and a few lines |
| the device's description, a small file `descriptor.bin` | one of the two commands below, or copy the file you have into the folder `device` of the project |
| the code of a client for a program without Qt, or for a microcontroller | `CreateClientCode.bat` in `telemetry-sdk`, a window for Windows ([about it](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/codegen/CreateClientCode.md)), or the third command |

```sh
python ../telemetry-sdk/tools/telemetry_codegen fetch --link tcp --host 127.0.0.1 --port 5577 --output device/descriptor.bin
python ../telemetry-sdk/tools/telemetry_codegen fetch --link serial --device COM6 --baud 115200 --output device/descriptor.bin
python ../telemetry-sdk/tools/telemetry_codegen generate device/descriptor.bin --targets cpp --namespace thermostat --output thermostat-client
```

They stand here as they are typed in the project's folder, with `telemetry-sdk` beside it. The first two only read; no other program may
be connected then. A project by names does not need the description: the code of such a client is made from it, and after a new firmware
it is fetched again the same way.

## By names or with types

This project asks the device **by names**. It connects to every device and every firmware, and says which names one does not have. So
it suits a program for other people, or for devices with different firmware.

One thing it cannot tell: that a value means something else now. When a new firmware gives `room/Limit` in K where it was in °C, the 25 in
your code becomes 25 K. So show the unit beside the number, as `Main.qml` does.

**With types**, made from the device's own description, the compiler finds a wrong name, and the program refuses another firmware
altogether: right for your own bench, wrong for a program you hand out. Today that is a client in C++ which the SDK's generator makes
([by hand](#by-hand-always)), a program of another kind than this one. Begin by names.

## Given to others

Build a Release beside the Debug one, and gather what it needs. On Windows:

```bat
cmake --preset here -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
mkdir build-release\give
copy build-release\thermostat.exe build-release\give
windeployqt --skip-plugin-types qmltooling --qmldir . --qmlimport ../installed/ux/lib/qml build-release\give\thermostat.exe
```

The folder `build-release\give` holds everything: about 140 MB, and a double click on `thermostat.exe` starts it on a computer with no Qt.
`--skip-plugin-types qmltooling` leaves out the plugins for a debugger, which can bring a part of Qt Quick 3D, under the GPL as
the next one is.

The curves of a plot are drawn with Qt Canvas Painter, a part of Qt that is
[under the GPL, version 3, or comes with a bought Qt](https://doc.qt.io/qt-6/qtcanvaspainter-index.html#licenses-and-attributions),
and every window built on UX carries it, one without a plot too. Inside your own firm you may use such a program as it is.
If you give it to others, a customer with the device for one, then either its source is open to them under the GPL, or you
buy Qt, or you build UX without that part: `--without-canvas-painter` at the end of the `install_packages.py` line above,
or `-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF` where you build UX yourself. Nothing else that UX uses has such terms: UX
and the SDK are under the MIT licence, and the other parts of Qt also under the LGPL, whose terms are Qt's to explain
([Qt Licensing](https://doc.qt.io/qt-6/licensing.html)); this page is no legal advice.

Without it the processor draws the curves. They look the same, but the plot moves on in steps, twenty a second at most,
where it otherwise glides (*Move smoothly* in its menu does nothing then), and the program stands still while they are
drawn. On a laptop, with a minute in view and a plot of 1200 x 600, that is 2 to 6 ms a frame for one to sixteen curves with
a reading every 10 ms. With a reading every 100 ms each curve is a real line, and it takes longer: 5 ms for two curves,
10 for four, 24 for eight, 80 for sixteen, and about twice as much in a plot twice as wide and as high. Up to four
curves (two in the large one) that fits between two pictures of a 60 Hz screen; from eight on the window begins to lag,
and with sixteen lively ones it is slow to use ([what was measured](../tests/plot_speed/README.md#what-was-measured)).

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
| "Telemetry UX 1.5 or newer was not found" | in the project of step 2 `cmake --preset here`: the preset names the folders. After moving them, write the new ones into `CMakeUserPresets.json` |
| "`Device.qml` says `pragma Singleton`, and Qt has to be told so too" | name the file in the line `telemetry_program(... CONNECTION ...)` and not in `QML_FILES` |
| a window with a file and a line | that is the mistake; the same is in the program's output |
| a panel that says "This panel has no log" | write `log: Device.log` into it; the program's output has its file and line |
| "cannot open output file thermostat.exe: Permission denied" | close the program, then build |
| on Windows, a message that `Qt6Core.dll` was not found | the kit's `bin` is not on `PATH` in this terminal |
| "the folder has letters other than plain Latin" | Qt's own tool does not find such a folder on Windows: choose another, a space is fine |

Further: [everything a program declares](QmlElements.md), [the panels](../lib/qml/Telemetry/UX/README.md),
[other starting points](ProjectStarter.md).
