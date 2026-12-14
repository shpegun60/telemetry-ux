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
| `available` | its last reading is good and of this connection; if not, `problem` says why |
| `text`, `value` | in words, every digit; and as a number, a bool or an enum's code (undefined past what a number holds exactly) |
| `wanted` | what a control shows: what `write()` last asked for until the device has it, the device's value otherwise |
| `unit`, `low`, `high`, `outOfRange` | what the device declares, and whether the reading is past it |
| `write(value)` | a number, a bool, an enum's name or a text, then read back; needs the session's `allowChanges` |
| `writable`, `writing`, `writeProblem` | whether it can, whether one is on its way or not read back yet, and why the last was not made |

All of a session's fields are read together: no field has a timer or a request
of its own, a path shown twice is read once, and one whose widget is destroyed
(a `Loader`, a `Repeater`, a page left; hidden alone does not count) is read no
more. The Watchlist reads for itself.

Of writes to one path only the newest waits, so a slider may call `write()` as
it moves. Bind a control's place to `wanted`, a label's text to `text`: the label
says what the device holds, the slider stays where it was put until the device
has it, and goes back when it does not take it.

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
