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

One line more, and the device's arrays are pictures in it, a wave as a line and a spectrum as bars:

```qml
TelemetryArrayPanel { session: dev; path: "scope/Samples" }
```

`import Telemetry` brings the connection, a window in the panels' colours, every
panel, and the elements a widget of your own binds to: values, Commands and Services,
plots, arrays. [A device's program in QML](../../doc/QmlElements.md) has them all.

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
