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
| `connection` | the SDK's `ConnectionSession`, for everything else |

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
