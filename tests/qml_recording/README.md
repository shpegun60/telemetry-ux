# A recording made and shown from QML

[`run.py`](run.py) builds the check against the installed packages and runs it: a page
with a `TelemetryRecorder`, a `TelemetryHistory` and a `TelemetryHistoryPlot`, over a
device served in the test by the SDK's `DeviceListener`. No board.

```sh
python3 -B tests/qml_recording/run.py --build-dir /tmp/qml-recording \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION` and `TELEMETRY_UX_BUILD_RECORDING`.

What it holds: not active, nothing is read and no file is made; active before there is
a device, it says so and begins when one comes; each value kept at the recorder's
pace while a field has it read ten times as often; the history following the run as
it is written, a number with its unit and range, a state by its name. The device gone
and back, and other values named, are the same run going on; another file, or
another device at the same address, a run of its own. The file read back by the
engine alone: who it came from, exact types, units. Stopped, the file is closed. A
file that is no recording is left byte for byte and said, so are a name that is none
and a folder that is not there; a second writer is told so and the first goes on. A
recorder destroyed while it writes leaves a whole run. A name alone is in the
program's own data folder; its runs are chosen one by one and shown all on one axis.
