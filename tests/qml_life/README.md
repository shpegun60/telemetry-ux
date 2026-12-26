# The life of every element

[`run.py`](run.py) builds the check against the installed packages and runs it, over a
device served in the test by the SDK's `DeviceListener`. No board.

```sh
python3 -B tests/qml_life/run.py --build-dir /tmp/qml-life \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION` and `TELEMETRY_UX_BUILD_RECORDING`.

It holds the one contract of [`SessionElement`](../../lib/qml/Telemetry/SessionElement.hpp)
for all of them at once: `TelemetryField`, `TelemetryArray`, `TelemetryCommand`,
`TelemetryService`, `TelemetryTraces`, `TelemetryRecorder`. Their signals are found
through Qt's own description of the types, so a new one is held from the day it is
declared. Each signal at its first and its second coming has a handler that

- destroys the element,
- destroys the one next to it,
- moves it to another path,
- takes its session away,
- closes the session,
- destroys the session,

while they connect, are read, written, called, recorded, pointed elsewhere and
back, and lose the device, round after round until **every handler has acted**: one
that never did fails the check by its name. The session then goes under those left,
and none may go on saying it is available, writable, writing, busy or recording.

The session's own signals are heard the same way, each in a session of its own that
the handler destroys, closes or opens again.

`TelemetryHistory` and `TelemetryHistoryTraces` have a file in the place of a session:
over a recording while it is written, their signals are heard by handlers that destroy
the one that told, the history or the recorder, take the history away, or turn it to
another file. That goes on for as long as handlers act, however long the disk takes to open
each recording: 24 rounds in which nobody did end it, and what the session and the recorder
were at then is in the log.

Run with `--sanitize` over sanitized packages it is what finds a use after free; CI
does both.
