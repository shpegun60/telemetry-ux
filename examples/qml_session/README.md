# A device's panels, the connection made in QML

The shortest program with Telemetry's panels: [`Main.qml`](Main.qml) makes the
connection and the window, [`main.cpp`](main.cpp) only starts it, and
[`CMakeLists.txt`](CMakeLists.txt) links one target, `TelemetryUX::qml`.

```qml
import Telemetry

TelemetryWindow {
    TelemetrySession { id: dev; host: "127.0.0.1"; port: 5577; autoConnect: true }
    EndpointTreePanel { provider: dev.provider }
}
```

`import Telemetry` brings `TelemetrySession`, `TelemetryWindow` (an
`ApplicationWindow` in the panels' colours) and every panel of `Telemetry.UX`.

| Of `TelemetrySession` | |
| --- | --- |
| `host`, `port` | where the device answers; a change is for the next `open()` |
| `autoConnect` | `open()` once at start; a connection that ends is not made again by itself |
| `open()`, `close()` | connect and disconnect |
| `connected`, `connecting`, `error` | the state, and why there is none, in words |
| `deviceName` | the name the device says it has |
| `allowChanges` | whether this program may change a device at all (off); on, a person still allows changes in a panel for each connection |
| `provider` | what the panels take; those of one provider share its selection, Watchlist, Plot and Batch |
| `newProvider()` | another set of panels over the same connection, with its own |
| `history` | for `TrendPanel` |
| `watchPaths` | what the Watchlist holds at the start: `["measure", "device/Config.gain"]` |
| `fieldInterval` | how often the `TelemetryField`s are read, in milliseconds (500) |
| `connection` | the SDK's `ConnectionSession`, for everything else |

For a widget of your own, one value by its path:

```qml
TelemetryField { id: voltage; session: dev; path: "measure/Voltage" }
TelemetryField { id: gain; session: dev; path: "device/Config.gain" }

Label { text: voltage.available ? voltage.text + " " + voltage.unit : "–" }
Slider {
    from: gain.low ?? 0; to: gain.high ?? 1
    value: gain.wanted ?? 0
    enabled: gain.writable
    onMoved: gain.write(value)
}
```

| Of `TelemetryField` | |
| --- | --- |
| `session`, `path` | which value: the path every panel shows and copies, inside a struct or an array too |
| `interval` | how often it is read, in milliseconds; 0, as the session's `fieldInterval` |
| `available` | its last reading is good and of this connection; if not, `problem` says why |
| `text`, `value` | in words, every digit; and as a number, a bool or an enum's code (undefined past what a number holds exactly) |
| `wanted` | what a control shows: what `write()` last asked for until the device has it, the device's value otherwise |
| `unit`, `low`, `high`, `outOfRange` | what the device declares, and whether the reading is past it |
| `write(value)` | a number, a bool, an enum's name or a text, then read back; needs the session's `allowChanges` |
| `writable`, `writing`, `writeProblem` | whether it can, whether one is on its way or not read back yet, and why the last was not made |

Everything a session's elements show is read by one reader: no field has a timer
or a request of its own. A path is asked for once, at the shortest interval
anyone wants it at, and everyone hears every reading; what the panels' Watchlist
reads at least as often is taken from there. One whose widget is destroyed (a
`Loader`, a `Repeater`, a page left; hidden alone does not count) is read no more.

Of writes to one path only the newest waits, so a slider may call `write()` as
it moves. Bind a control's place to `wanted`, a label's text to `text`: the label
says what the device holds, the slider stays where it was put until the device
has it, and goes back when it does not take it.

A plot names its paths, or its curves where one has a look of its own:

```qml
TelemetryPlot {
    session: dev
    paths: ["measure/Voltage", "measure/Current"]
    interval: 100
    timeSpan: 60000
}

TelemetryPlot {
    session: dev
    TelemetryCurve { path: "measure/Voltage"; color: "#58a6ff" }
    TelemetryCurve { path: "measure/Current"; multiplier: 10 }
}
```

| Of `TelemetryPlot` | |
| --- | --- |
| `session`, `paths`, `curves` | what is drawn: sixteen at most; the curves are the program's, so none is taken off or dropped on by hand |
| `interval`, `timeSpan` | how often they are read and how much is in view, in milliseconds. The last ten minutes are kept, in memory |
| `following` | the newest readings stay in view, until a person moves the time |
| `problem` | why a curve is not drawn; said on the plot too |
| `traces` | the readings themselves (`latest(path)`, `count(path)`) |

Its cursor, zoom, lanes, limits and Measure are the Plot's of every panel set. No
Watchlist is behind it, and none is started. For a layout of your own around the
graph, `TelemetryTraces` is the same without the picture: give its `traces` to a
`TracePlot`.

An array of numbers is read whole, so its samples are one answer of the device's:

```qml
TelemetryArray { id: wave; session: dev; path: "scope/Samples"; interval: 200 }
TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }

TelemetryArray { id: spectrum; session: dev; path: "scope/Spectrum"; interval: 500 }
TelemetryArrayPlot { array: spectrum; step: 50; stepUnit: "Hz"; form: ArrayView.Bars }
```

| Of `TelemetryArray` | |
| --- | --- |
| `session`, `path`, `interval` | which array, a Field or one inside it, and how often. Read once for everyone who shows it, and never faster than the device answers |
| `values`, `count`, `unit`, `low`, `high` | the last reading as numbers, and what the device declares for them |
| `available`, `problem` | as a field has them; a device gone leaves the last reading, marked |

| Of `TelemetryArrayPlot` | |
| --- | --- |
| `array` | what is drawn |
| `first`, `step`, `stepUnit` | where each number stands: `first + index * step`; shown in the prefix that reads best (`ms`, `kHz`) |
| `form` | `ArrayView.Line`, or `ArrayView.Bars` for lines of a spectrum |
| `from`, `to` | the value axis, where it is not fitted to the numbers |
| `cursor`, `cursorText` | the number under the pointer or reached by the arrows, Home and End |

Every peak is drawn, however many samples share a pixel. That the samples of one
answer belong together is the device's to see to: a getter that copies a finished
frame, not the buffer a conversion is filling.

A Command or a Service the same way:

```qml
TelemetryCommand { id: restart; session: dev; path: "system/Restart" }
Button { text: "Restart"; enabled: restart.available && !restart.busy; onClicked: restart.execute() }

TelemetryService { id: scale; session: dev; path: "control/Scale" }
Button { onClicked: scale.call({ value: 2, factor: 3 }) }
Label { text: scale.response?.result ?? "–" }
```

| Of `TelemetryCommand` and `TelemetryService` | |
| --- | --- |
| `session`, `path` | which call |
| `available`, `problem` | the device has it and the session allows changes; if not, why |
| `execute(request)`, `call(request)` | the request by its members' names, every one of them; nothing for a call that takes none. What does not fit is refused before anything is sent |
| `busy` | one is on its way; another meanwhile is not made, nor kept |
| `outcome`, `outcomeText` | how the last one ended: `TelemetryCall.Done`, `Accepted` (the device took it and has not said it is finished), `Refused`, or `Unknown`: the reply was lost, and it may have run. Nothing is repeated by itself |
| `finished()` | once for every call, when it has ended; not for one on its way when `path` or `session` changes: that call is dropped, though the device may still run it |
| `response` (a Service's) | the last answer by its members' names; an enum is its name, an integer past what a number holds exactly its text |

Build it against installed packages, the SDK with `qt_connection` and UX with
`TELEMETRY_UX_BUILD_QT_CONNECTION=ON`:

```sh
cmake -S examples/qml_session -B build -DCMAKE_PREFIX_PATH="/path/to/sdk;/path/to/ux;/path/to/qt"
cmake --build build && build/telemetry-qml-session --port 5577
```

Any device on TCP will do: the client's emulated device listens on 5577. A host
that needs the connection in C++ makes its own, as
[`examples/qt_connection`](../qt_connection/README.md) does; the panels are the same.
[`tests/qml_session`](../../tests/qml_session/README.md) drives this window.
