# Your device in 15 minutes

Two small programs: a device, and a window for it. The device is a thermostat
that runs on your computer until you have a board; the window shows its
temperature, sets its target with a slider, draws both, and has two ready panels beside them.
You write the device's data once. The window does not know the device beforehand:
it learns the names, types, units and ranges when it connects.

You need Git, Python 3.10 and Qt 6.12 with CMake 3.25, Ninja and a C++20 compiler (the
Qt installer brings all three), on Windows or Linux. Of Qt's additional libraries take
Qt Canvas Painter; [without it](#given-to-others) works too. No board.

Every command below stands on one line and is the same in any terminal. In them
`/path/to/Qt/6.12.0/kit` is your Qt kit: `C:/Qt/6.12.0/mingw_64` on Windows,
`/home/me/Qt/6.12.0/gcc_64` on Linux. `cmake`, `ninja` and the compiler must be on `PATH`;
on Windows, in a Command Prompt:

```bat
set PATH=C:\Qt\6.12.0\mingw_64\bin;C:\Qt\Tools\mingw1510_64\bin;C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;%PATH%
```

## 1. Install the two packages, once

The quarter of an hour starts after this step: the packages are built from their
sources, the first time only. The `checkout` line puts the SDK at the revision this
UX is released with (the one in [`release-pair.json`](../.github/release-pair.json));
the installer says so when the SDK beside it is at another one, and builds it anyway.
For recording and a serial port too, the installer takes one more option, named in
[Recording](QmlElements.md#recording) and [over a serial port](QmlElements.md#over-a-serial-port).

```sh
git clone https://github.com/shpegun60/telemetry-sdk
git -C telemetry-sdk checkout 9cfab445bd0c2ab5b3c01966dd6b0170ad0077a8
git clone https://github.com/shpegun60/telemetry-ux
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output installed
```

## 2. Create the project and build it

```sh
python telemetry-ux/tools/create_project.py --target qt-device --name Thermostat --output Thermostat --sdk-prefix installed/sdk --ux-prefix installed/ux --qt-prefix /path/to/Qt/6.12.0/kit
cd Thermostat
cmake --preset local
cmake --build --preset local
```

The project is yours: five short files and a `README.md`. Qt Creator opens it by its
`CMakeLists.txt` too.

## 3. Run both

In the project's `build` directory, the device in one terminal and the window in
another. On Windows a new Command Prompt does not have the `PATH` line above: set it
again in the second one, or open that one from the first by typing `start cmd`, which
passes it on.

```sh
./thermostat-device
./thermostat-window
```

(On Windows without the `./`.) Move the slider: the room warms up. Stop the device: the
window says so; start it and press Connect (the window does not look for the device
again by itself: its `reconnectInterval` is 0). In the tree, tick what else you want
in the Watchlist, then press Start in the Watchlist: its rows show "–" and "not started"
until you do.

## What you have written

### The device's data

[`Device.hpp`](../examples/qt_device/Device.hpp):

```cpp
struct Settings {
	float target = 21.5F;
	Mode mode = Mode::Heating;
};
```

Plain structs. The names of the members are the names you see in the window; no
list of them is written anywhere.

[`Device.hpp`](../examples/qt_device/Device.hpp):

```cpp
template<>
struct telemetry::reflection::TypeReflection<Settings> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("target", "\u00b0C"), telemetry::range("target", 5, 30));
};
```

What the device says of a number: its unit and its range. The slider takes its ends
from here. Leave it out and everything still works, without units.

### What is served

[`Device.hpp`](../examples/qt_device/Device.hpp):

```cpp
inline constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field("Settings", thermostat.settings, &Thermostat::accept)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
```

Groups, and in them values and commands under the names you choose: that gives the
paths `room/Temperature`, `room/Settings.target`, `system/Restart`. `std::cref`
makes a value read-only.

The range is what the device *says*; what it *takes* is its own decision, for every
program that writes to it:

[`Device.hpp`](../examples/qt_device/Device.hpp):

```cpp
	static telemetry::WriteResult accept(const Settings& asked) noexcept
	{
		const bool sensible = asked.target >= 5 && asked.target <= 30 && asked.mode <= Mode::Cooling;
		return sensible ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
	}
```

### The device on this computer

[`device.cpp`](../examples/qt_device/device.cpp):

```cpp
	static tcp::DeviceServer<model, {.pushFields = 8}> server;
	qt::DeviceListener listener{server};
```

The server answers for the model; the listener gives it a TCP port of this
computer's. One program is served at a time.

### The window

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
    TelemetrySession {
        id: dev
        objectName: "session"
        autoConnect: true
        allowChanges: true
        watchPaths: ["room"]
    }
    TelemetryField { id: temperature; objectName: "temperature"; session: dev; path: "room/Temperature" }
    TelemetryField { id: target; objectName: "target"; session: dev; path: "room/Settings.target" }
    TelemetryField { id: uptime; objectName: "uptime"; session: dev; path: "system/Uptime" }
    TelemetryCommand { id: restart; objectName: "restart"; session: dev; path: "system/Restart" }
```

One connection, and a value or a command by its path for each widget of yours. (`objectName` is
for this repository's check; drop it.) A label shows `text`, a control takes
`wanted`:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
            Slider {
                objectName: "slider"
                Layout.fillWidth: true
                from: target.low ?? 0
                to: target.high ?? 1
                stepSize: 0.5
                value: target.wanted ?? 0
                enabled: target.writable
                onMoved: target.write(value)
            }
```

A button calls the command:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
                Button {
                    objectName: "restartButton"
                    text: qsTr("Restart")
                    enabled: restart.available && !restart.busy
                    onClicked: restart.execute()
                }
```

Nothing is polled by hand: all the fields of a session are read together. The
ready panels take the connection's provider:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
        EndpointTreePanel {
            objectName: "tree"
            provider: dev.provider
            Layout.preferredWidth: 300
            Layout.minimumWidth: 270
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
```

And a plot names what it draws:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
            TelemetryPlot {
                objectName: "plot"
                session: dev
                paths: ["room/Temperature", "room/Settings.target"]
                interval: 200
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
```

It needs no Watchlist. The temperature is asked for once, at the plot's 200 ms, and
the label shows those readings too.

## Make it yours

Give the thermostat a humidity. In `Device.hpp`, a member and a line in the model:

```cpp
	float humidity = 45;
```

```cpp
                     telemetry::field("Humidity", std::cref(thermostat.humidity)).unit("%"),
```

Build, start the device again, press Connect: `room/Humidity` is in the tree and can
be watched. The window was not touched. For a widget of its own:

```qml
    TelemetryField { id: humidity; session: dev; path: "room/Humidity" }
```

```qml
            Label { text: humidity.text + " " + humidity.unit }
```

## Then the board

`Device.hpp` goes into the firmware as it is: it includes the SDK's
`<telemetry/Device.hpp>` and nothing of a computer's. `device.cpp` stays here; in its
place the firmware's TCP task hands what it receives to the same
`tcp::DeviceServer` and sends what it answers
([the SDK's TCP server](https://github.com/shpegun60/telemetry-sdk/blob/v1.0.0/lib/integration/tcp/README.md)).
In the window, the address:

```qml
        host: "192.168.1.50"
```

The same window then shows the board.

## Given to others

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

On Windows `windeployqt` puts beside your program what it needs of Qt:
`windeployqt --skip-plugin-types qmltooling --qmldir <your sources> --qmlimport <the installed ux>/lib/qml <your program>.exe`.
The first option leaves out the plugins for a debugger, which can bring a part of Qt Quick 3D, under the GPL as well.

Further: [everything a program declares](QmlElements.md), recording included,
[the panels](../lib/qml/Telemetry/UX/README.md),
[other starting points](ProjectStarter.md).
