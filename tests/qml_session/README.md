# The connection made in QML

[`run.py`](run.py) builds [the example](../../examples/qml_session/README.md) against the
installed packages as a program of its own, then drives its window, unchanged,
over a device served in the test by the SDK's `DeviceListener`. No board.

```sh
python3 -B tests/qml_session/run.py --build-dir /tmp/qml-session \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION`.

What it holds: the types are there with nothing registered from C++; the window
connects at start by the port given before it was complete, and names the
device; the panels read, watch and take pushes; the application's permission to
change is over every panel's; a second provider has its own selection; the
connection ends and returns from the window's button, and an address being typed
moves nothing; an address that names no device is said in words; the window
closes with the device connected. A QML warning fails it.
