# A device's program in QML

Everything a program of one's own declares, in one place. **Frozen since 1.0.0:** what this page documents
is API; a member removed or changed needs a major version and a [MIGRATION](../MIGRATION.md#100-the-api-frozen-december-2026)
entry, and `tests/qml_recording` fails on a documented member that is gone, as it does on an undocumented one. To start from nothing, go
through [Your device in 15 minutes](YourDeviceIn15Minutes.md) first.

```qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    width: 900; height: 600; visible: true

    TelemetrySession { id: dev; host: "192.168.1.50"; autoConnect: true; allowChanges: true }
    TelemetryField { id: voltage; session: dev; path: "measure/Voltage" }
    TelemetryField { id: gain; session: dev; path: "device/Config.gain" }
    TelemetryCommand { id: reset; session: dev; path: "system/Reset" }

    ColumnLayout {
        anchors.fill: parent
        Label { text: voltage.available ? voltage.text + " " + voltage.unit : voltage.problem }
        Slider { from: gain.low ?? 0; to: gain.high ?? 1; value: gain.wanted ?? 0; enabled: gain.writable; onMoved: gain.write(value) }
        Button { text: "Reset"; enabled: reset.available && !reset.busy; onClicked: reset.execute() }
        TelemetryPlot { session: dev; paths: ["measure/Voltage"]; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
```

| | |
| --- | --- |
| [`TelemetrySession`](#telemetrysession) | the connection |
| [`SerialLink`](#over-a-serial-port) | a device behind a serial port (`import Telemetry.Serial`) |
| [`TelemetryConnectionBar`](#telemetryconnectionbar) | the address or the serial port, the button, the state and why there is no device |
| [`TelemetryWindow`](#telemetrywindow) | a window in the panels' colours |
| [`TelemetryField`](#telemetryfield) | one value: read, shown, written |
| [`TelemetryCommand`, `TelemetryService`](#telemetrycommand-and-telemetryservice) | one call |
| [`TelemetryPlot`](#telemetryplot) | values over time, from memory |
| [`TelemetryArray`, `TelemetryArrayPlot`](#telemetryarray-and-telemetryarrayplot) | samples of a signal, lines of a spectrum |
| [`TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPlot`](#recording) | values over weeks, in a file (`import Telemetry.Recording`) |

Every panel of [`Telemetry.UX`](../lib/qml/Telemetry/UX/README.md) comes with the same
import. Those that show the device's values and calls take `provider: dev.provider`: `EndpointTreePanel`,
`EndpointPanel`, `WatchlistPanel`, `BatchPanel` and `TracePlot`. The three for the device's files -
`DeviceFilesPanel`, `DeviceTransfersPanel`, `FileViewer` - take models that a program makes in C++, and no
session ([Device files](../lib/qml/Telemetry/UX/README.md#device-files)). The Watchlist comes folded, showing only
its title; one that has the room to itself says so, so that its rows are shown:

```qml
WatchlistPanel { provider: dev.provider; collapsible: false; Layout.fillWidth: true; Layout.preferredHeight: 230 }
```

(`expanded: true` shows the rows and leaves the title to fold them again.)

## What holds for all of them

- **`session` and `path` say which.** The path is the one every panel shows and
  copies: `measure/Voltage`, `device/Config.gain`, `scope/Samples[3]`. Both may be bound.
- **Nothing is started by hand, and it ends with the element.** One destroyed by its
  `Loader`, `Repeater` or page is asked for no more; hidden alone, it is.
- **A value is asked for once**, at the shortest interval anyone wants, however many
  elements show it, and everyone hears every reading. What the panels' Watchlist reads
  at least as often is taken from there. Intervals are in milliseconds.
- **`available` and `problem`.** Where something cannot be had, `problem` says why in
  words that can be shown: no device, no such path, a Command where a value was named.
- **`status` is the same for a program**, which must not read words that are translated:

  | | |
  | --- | --- |
  | `Telemetry.Ok` | as it was asked: `available`, connected, recording |
  | `Telemetry.Idle` | nothing is asked: no session (also one that was destroyed), no path, not active, not open |
  | `Telemetry.Waiting` | asked and not there yet: connecting, the first reading, a file begun |
  | `Telemetry.NoDevice` | no device is connected |
  | `Telemetry.NoSuchPath` | this device has nothing of that kind at that path |
  | `Telemetry.NotAllowed` | the program does not change the device |
  | `Telemetry.Failed` | refused, by the device, the connection or the disk |

  How a write or a call ended is `writeOutcome` and `outcome`: `Telemetry.Done`, `Accepted`
  (a Command taken and not finished), `Refused` (not done: refused here, by the device, or
  never sent), `Unknown` (the reply was lost: **it may have been done**), `None` meanwhile.
- **`allowChanges` of the session is the program's one gate** for writes, Commands and
  Services. Off, as it is by default, nothing here changes a device. A panel still
  asks the person for each connection.
- **Nothing is refused silently and nothing is repeated by itself.** A write or a call
  that was not made says why (`writeOutcomeText`, `outcomeText`; a call made while another is
  still on its way says so, and `finished()` is not told for it), and returns `false`; a lost
  reply is said as that.
- **A handler may do anything**: write, call, destroy the element or another one, move
  it to another path, end or destroy the session. All of a change is there before the
  first of its signals.
- **A session destroyed is a connection that ended for good**: `session` is null,
  nothing goes on saying it is available or recording, and what was read last stays,
  as it does while a device is away.

## TelemetrySession

| | |
| --- | --- |
| `host`, `port` | where the device answers, `127.0.0.1` and `5577`; a change is for the next `open()` |
| `link` | another way to the device, a `TelemetryLink`: [`SerialLink`](#over-a-serial-port). While one is set, `host` and `port` are not used |
| `open()`, `close()` | connect and disconnect |
| `autoConnect` | `open()` once at start |
| `reconnectInterval` | how long after a connection ended, or could not be made, it is made again; 0, the default: never. From `open()` until `close()`. A program nobody watches wants it |
| `connected`, `connecting`, `problem` | the state, and why there is no device. While `reconnectInterval` tries again the last reason stays, until there is a device or another reason |
| `trying` | there is no device and it is being looked for: an attempt runs, or `reconnectInterval` will make the next. It does not come and go with each attempt, as `connecting` does. May still change |
| `missing` | the paths that elements of this session name and this device does not have, or has as something else: a value, an array, a Command, a Service, a plot's curve, a recorded value. Empty while no device is connected. May still change |
| `deviceName` | the name the device says it has |
| `allowChanges` | whether this program may change a device at all; off by default |
| `fieldInterval` | how often the fields are read that say no interval of their own: 500 |
| `watchPaths` | what the Watchlist holds once the first device is there; a group's path gives all its values |
| `provider`, `newProvider()` | what the panels take; those of one provider share its selection, Watchlist, Plot and Batch |
| `connection` | the SDK's `ConnectionSession`, for everything else: files, the device's identity |

### Over a serial port

```qml
import Telemetry
import Telemetry.Serial

TelemetrySession {
    id: dev; autoConnect: true; reconnectInterval: 2000
    link: SerialLink { id: uart; portName: "COM6"; baudRate: 115200 }
}
ComboBox { model: uart.ports; onActivated: uart.portName = currentText }
```

| | |
| --- | --- |
| `portName` | `COM6`, `/dev/ttyACM0`; a change is for the next `open()` |
| `baudRate` | 115200 by default; 8 data bits, no parity, one stop bit, no flow control |
| `ports`, `refreshPorts()` | this computer's serial ports, as `refreshPorts()` last found them |
| `portDescriptions` | what each of `ports` is, in the same order: "STMicroelectronics STLink Virtual COM Port"; "" where the system says nothing. May still change |
| `label`, `problem` | "COM6 at 115,200 baud"; why it cannot be opened, "" when it can |

The device speaks the SDK's serial profile: COBS frames with a CRC, as the NUCLEO
example does. The session and its elements are the same over it as over TCP.
A port that cannot be opened is a connection that could not be made, said
in `problem` ("Cannot open serial port: ..."); `reconnectInterval` tries it again.

`Telemetry.Serial` is a module of its own, in the package's `qml_serial` component
(`TELEMETRY_UX_BUILD_SERIAL`): a program without it links no Qt Serial Port.

The packages the [15-minute page](YourDeviceIn15Minutes.md) installs hold it. It needs
`--recording-and-serial` and a checkout of [COBS](https://github.com/shpegun60/cobs),
which the SDK's serial transport is built from (it also builds `qml_recording`, below):

```sh
git clone https://github.com/shpegun60/cobs
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output installed --recording-and-serial --cobs-root cobs
```

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml_serial)
target_link_libraries(app PRIVATE TelemetryUX::qml_serial)
```

## TelemetryConnectionBar

```qml
TelemetryConnectionBar {
    session: dev
    links: [SerialLink {}]
    Layout.fillWidth: true
    Button { text: "Settings"; onClicked: settings.open() }
}
```

Where the device is, the button, how the connection stands and why there is no device: ready for the top of a window, from
280 pixels wide. Enter in a field connects. New in 1.5.0, and it may still change.

| | |
| --- | --- |
| `session` | the connection it shows and works |
| `links` | the ways beside the network, usually one [`SerialLink`](#over-a-serial-port): then a person chooses between the network and a serial port, by what the ports are, or types one. Without them there is the network alone; a session with a `link` of its own has that one named |
| | A session that begins on a serial port has the same link: `readonly property SerialLink serial: SerialLink { portName: "COM6" }` and `link: serial` in the session, `links: [dev.serial]` in the bar |
| `category` | where its memory is among the program's settings: `"Connection"`. `""`: it remembers nothing |
| `content` | what is written inside it, after the state |

- **It remembers what a person chose**, and that wins over the address the program begins with. With `autoConnect` the session
  connects there at the next start. The settings are the program's own: `QCoreApplication::setOrganizationName()` and
  `setApplicationName()` in `main()` say whose.
- **A second device has a bar of its own, with a `category` of its own.** Two bars of two sessions under one name are a
  warning in the log, for each would open the other's device next time.
- **The reason stands still** while `reconnectInterval` tries again, and the button is *Cancel* all that time.
- **What the program names and this device does not have** stands under the word that it is connected: "This device has no
  room/Limit" ([`missing`](#telemetrysession)).

## TelemetryWindow

An `ApplicationWindow` whose palette is the panels': the controls beside them take it. The panels
take the Theme's colours in any window, this one or a plain `ApplicationWindow` (they derive from
`ThemedPane`; `TracePlot` writes the same roles and paints the same ground itself, its first child, `plotGround`); the
window's palette is for what stands beside them.
Select the style before the engine is made, and load the window; both are in `<Telemetry/Program.hpp>`, new in 1.5.0, and may
still change:

```cpp
telemetry::ux::useTelemetryStyle();
QQmlApplicationEngine engine;
return telemetry::ux::showWindow(engine, "Thermostat", "Main") ? application.exec() : 1;
```

`showWindow()` loads `Main.qml` of the program's module and shows it. When it cannot be made, a window says in which file and
line and why, as the log does, and the program ends with 1 once that window is closed. Without this header:
`QQuickStyle::setStyle("TelemetryDark")`, `QQuickStyle::setFallbackStyle("Basic")` and the engine's own `loadFromModule()`.

In `CMakeLists.txt` one line does the rest, after `qt_add_qml_module()`:

```cmake
telemetry_program(thermostat CONNECTION Device.qml)
```

`CONNECTION` names the files with `pragma Singleton` that hold a `TelemetrySession`, one for each device; Qt has to be told that
they are singletons, and this does it. In a Debug build QML can be debugged and previewed; in any other a program on Windows has
no console window beside its own. New in 1.5.0, and it may still change.

## TelemetryField

```qml
TelemetryField { id: gain; session: dev; path: "device/Config.gain"; interval: 200 }
```

| | |
| --- | --- |
| `interval` | 0, the default: the session's `fieldInterval` |
| `text` | the value in words: every digit of a number, `true`, an enum's name |
| `value` | as a number, a bool or an enum's code; undefined before the first reading, and for an integer past what a number holds exactly |
| `unit`, `low`, `high`, `outOfRange` | what the device declares, and whether the reading is past it |
| `write(value)` | a number, a bool, an enum's name or a text, then read back; `true` when it was sent (or is waiting its turn), `false` when it was refused, with the words in `writeOutcomeText`. Of several to one path only the newest waits, so a slider may call it as it moves |
| `wanted` | what a control shows: what was last asked until the device has it, the device's value otherwise |
| `writable`, `writing`, `writeOutcomeText` | whether it can be written, whether a write is on its way or not read back yet, and the words for why the last was not made or not known (beside `writeOutcome`) |

**Bind a label to `text` and a control to `wanted`.** The label says what the device
holds. The slider stays where it was put until the device has it, and goes back when
the device does not take it; bound to `value`, every reading would pull it back.

## TelemetryCommand and TelemetryService

```qml
TelemetryCommand { id: start; session: dev; path: "control/Start" }
Button { onClicked: start.execute({ rate: 1.5, mode: "Run", times: 2 }) }

TelemetryService { id: scale; session: dev; path: "control/Scale" }
Button { onClicked: scale.call({ value: 2, factor: 3 }) }
Label { text: scale.response?.result ?? "–" }
```

| | |
| --- | --- |
| `execute(request)`, `call(request)` | the request by its members' names, every one of them; nothing for a call that takes none. What does not fit is refused before anything is sent. They return `true` when the call was made and `false` when it was not (refused, or another call still on its way), with the words in `outcomeText` |
| `busy` | one is on its way. Another meanwhile is not made, nor kept |
| `outcome` | how the last one ended: `Telemetry.Done`, `Accepted`, `Refused`, `Unknown` |
| `outcomeText` | why it was refused or is not known; empty when it was done |
| `finished()` | once for every call, when it has ended. Another path or session drops a call on its way: the device may still run it, and its end is not told |
| `response` (a Service's) | the last answer by its members' names; an enum is its name, an integer past what a number holds exactly its text |

## TelemetryPlot

```qml
TelemetryPlot { session: dev; paths: ["measure/Voltage", "measure/Current"]; interval: 100; timeSpan: 60000 }

TelemetryPlot {
    session: dev
    TelemetryCurve { path: "measure/Voltage"; color: "#58a6ff" }
    TelemetryCurve { path: "measure/Current"; multiplier: 10 }
}
```

| | |
| --- | --- |
| `paths`, `curves` | what is drawn, sixteen at most. The curves are the program's: none is taken off or dropped on by hand |
| `interval`, `timeSpan` | how often they are read, and how much is in view: 100 and 60000. The last ten minutes are kept, in memory |
| `following` | the newest readings stay in view, until a person moves the time |
| `problem` | why a curve is not drawn; said on the plot too |
| `traces` | the readings: `latest(path)`, `count(path)` |

Cursor, zoom, lanes for states, the device's limits and Measure are the Plot's of every
panel. `TelemetryTraces` is the same without the picture, for a `TracePlot` with a
header of your own: `TracePlot { traces: readings.traces; curvesFixed: true }`.

## TelemetryArray and TelemetryArrayPlot

```qml
TelemetryArray { id: wave; session: dev; path: "scope/Samples"; interval: 200 }
TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }

TelemetryArray { id: spectrum; session: dev; path: "scope/Spectrum" }
TelemetryArrayPlot { array: spectrum; step: 50; stepUnit: "Hz"; form: TelemetryArrayPlot.Bars }
```

One reading is one request, so the samples are what the device gave in one answer.
That they belong together is the device's to see to: **a getter that copies a finished
frame, not the buffer a conversion is filling.**

| Of `TelemetryArray` | |
| --- | --- |
| `interval` | 500; never faster than the device answers |
| `values`, `count`, `unit`, `low`, `high` | the last reading as numbers, and what the device declares for them |

| Of `TelemetryArrayPlot` | |
| --- | --- |
| `array`, `curveColor` | what is drawn, and in which colour |
| `first`, `step`, `stepUnit` | where each number stands, `first + index * step`; shown in the prefix that reads best, `ms`, `kHz` |
| `form` | `TelemetryArrayPlot.Line` or `TelemetryArrayPlot.Bars` |
| `from`, `to` | the value axis, where it is not fitted to the numbers |
| `cursor`, `cursorText` | the number under the pointer, or reached by the arrows, Home and End |

`TelemetryArrayView` is the graph alone, for a picture of one's own: the same `array`,
`first`, `step`, `stepUnit`, `form`, `from` and `to`, its looks in `curveColor`,
`gridColor`, `labelColor`, `cursorColor` and `font`, and `cursorText` for what is under the
cursor.

Every peak is drawn, however many samples share a pixel. An array past one transfer
(64 KB) cannot be read yet, and no spectrum is computed here: what is drawn is what
the device gave.

## Recording

The packages the [15-minute page](YourDeviceIn15Minutes.md) installs hold it: it is built with
`--recording-and-serial`, as [the serial port](#over-a-serial-port) is.

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml_recording)
target_link_libraries(app PRIVATE TelemetryUX::qml_recording)
```

```qml
import Telemetry.Recording

TelemetrySession { id: dev; autoConnect: true; reconnectInterval: 5000 }
TelemetryRecorder {
    id: recorder
    session: dev
    file: "measurements.sqlite"
    paths: ["measure/Voltage", "measure/Current"]
    active: true
}
TelemetryHistory { id: past; recorder: recorder }
TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
TelemetryHistoryPlot { id: today; history: past; paths: ["measure/Current"] }
ComboBox { model: today.runs; textRole: "title"; onActivated: index => today.selectRun(index) }
```

No plot has to be open to record, and a plot knows nothing of the file. A program that
does not import this links no SQL.

| Of `TelemetryRecorder` | |
| --- | --- |
| `file`, `filePath` | a name ending in `.sqlite` in the program's own data folder, or a whole path; and where that is. A recording that is there goes on as another run |
| `paths`, `interval` | what is kept, and how often each is: 1000. However often others have it read |
| `active` | a wish: it records while there is a device, and goes on when it is back, the time between a gap. Another device at that address is another run |
| `recording`, `saved`, `runId` | whether it writes now, how many reads of this run are in the file, the run's name there |
| `problem` | why it does not record though it is active. It is tried again by itself |

| Of `TelemetryHistory` | |
| --- | --- |
| `recorder`, or `file` | what is being recorded, followed as it is written; or what was |
| `filePath` | where that is |

A history is the file, read once for every plot of it. What is looked at is each plot's
own: two of one history have their runs, values and zoom apart.

| Of `TelemetryHistoryPlot` | |
| --- | --- |
| `history`, `paths` | whose runs, and what is drawn of one where it has it. The rest is the plot's, as above |
| `runs`, `run`, `runIndex`, `allRuns` | the runs of the file, newest first, and the one shown: the newest, the one being written followed |
| `selectRun(index)`, `selectAllRuns()` | another, or every run on one axis; it stays until another is chosen |
| `values` | what the run has |
| `problem` | why it cannot be read |

`TelemetryHistoryTraces` is the same without the picture, for a plot of one's own.

The exact values are kept, with their units, ranges and enum names, in the file format
of the [Telemetry Client](https://github.com/shpegun60/telemetry-qt-client): it opens
what any program recorded. The format is compact (about 36 bytes a sample on disk, every index counted); a recording of an older format is refused in words and not read. The engine alone, without QML, is
[`TelemetryUX::recording`](../lib/recording/README.md).
