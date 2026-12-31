# A session over a serial port

[`run.py`](run.py) builds the check against the installed packages (`qml_serial`) and
runs it. First, what a `SerialLink` says before anything is opened: no port, a baud
rate it does not take, its target. A session says why it opens nothing, and a port
this computer does not have is a connection that could not be made, said as one.

Then, with `TELEMETRY_SDK_SOURCE` set, the ports of a computer that is not there, whose driver can be slow or stuck:
`refreshPorts()` has them in the next line and is held for a tenth of a second at most, `lookForPorts()` not at all, the
only one on USB is the likely one.

Then, on Linux with `TELEMETRY_SDK_SOURCE` and `COBS_ROOT` set, a device on the far end
of a PTY: the SDK's board protocol over its COBS profile, fed byte by byte. A
`TelemetrySession` with a `SerialLink` connects to it. A `TelemetryField` reads the
first one-number Field by its path, then the session is closed and opened again.
Then the lines of [`examples/into_your_program`](../../examples/into_your_program/README.md), for Qt Quick and for Qt Widgets, over a cable
that is pulled and put in again: the program says that the device is gone, and the number is back with nobody touching it.

```sh
TELEMETRY_SDK_SOURCE=/path/to/telemetry-sdk COBS_ROOT=/path/to/cobs \
python3 -B tests/qml_serial/run.py --build-dir /tmp/qml-serial \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

With `TELEMETRY_SERIAL_PORT=COM6` the same is done over that port, with the board's
firmware on it (the SDK's `examples/nucleo_h7s3l8`). Put that firmware on the board
the way the SDK's hardware runner does: back up the whole Flash first, then restore
it and compare a fresh readback afterwards. On 19 December 2026 a NUCLEO-H7S3L8
carrying the SDK's 12 December ReadMany image answered over COM6. `device/Counter`
read 18446744073709551615, the `UINT64_MAX` that firmware publishes. The board was
then restored and its readback matched the backup.
