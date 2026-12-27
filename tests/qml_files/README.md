# The device's files of a session

What `TelemetrySession.files` gives a program ([TelemetryFiles.hpp](../../lib/qml/Telemetry/TelemetryFiles.hpp)), over the installed
packages: two pumps, one of them with another firmware too, and two that do not say who they are, at one address on localhost.
No board, no window, no panel.

```sh
python3 -B tests/qml_files/run.py --build-dir /tmp/qml-files \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix `TELEMETRY_UX_BUILD_QT_CONNECTION`.

**The first promise: a copy that was changed is never lost without an answer.** [`copies.cpp`](copies.cpp) changes every copy
on the disk, of two devices in two folders, and the device's version beside each. Then it takes every two of ten events, in both
orders: read again, replace your copy, change it once more, reconnect, read in the very turn the connection is there, the cable pulled, another device at the same
address, another folder, the tab closed, the program ended and started again. The second comes when the first is over, in the same
turn, or while a file is half read. After each the bytes are the changed ones, or a question about those very bytes was answered with *Replace*,
and no device's bytes lie in the folder of another. Each pair has one of the three moments, another for each answer; `TELEMETRY_ALL=1` in the
environment tries every pair with all of them.

| Scenario | The copy was changed |
| --- | --- |
| `copies` | by another program; the device's file opens beside it |
| `copies-ask-first` | the same, in a program that asks before that; every answer, at once and late |
| `copies-tab`, `copies-edits`, `copies-edits-ask-first` | in its tab and saved; with more edits not saved |
| `copies-unknown` | and nobody knows what the device had |
| `copies-nameless` | and the device does not say who it is |

[`main.cpp`](main.cpp) has the rest:

| Scenario | It holds |
| --- | --- |
| `asleep` | a session whose files nobody uses sends as many bytes as a connection made by hand, and makes no folder |
| `nothing-kept` | `folder: ""` writes nothing anywhere, whatever is called, but a download, where it is told to |
| `place` | where the copies go, and that nothing is made before the device has said who it is |
| `versions` | the device's file beside a changed copy: three readings with one change keep two; what is edited there, and what changes while it is read |
| `questions`, `ask-first` | one question at a time, what waits behind it, answers that come too late or for something else, a device that goes meanwhile, and nobody there to ask |
| `downloads` | one file and several, what is there already, never onto a copy whatever it is called, a file that is open, the lines in the log |
| `failures` | a failure is a problem with *Try again* until it went well or its row is cleared; on another connection it says so |
| `lock` | the session's `allowChanges` reaches the writes in Transfers |
| `turns` | what is opened goes before the downloads that wait, and says what it waits for |
| `firmware` | the old firmware's descriptor is kept, once |
| `programs` | over a program's own connection and log, of its log only the problems are ours |
| `written`, `page`, `goodbye` | as a program in QML writes it; the question as [the page](../../doc/QmlElements.md#the-devices-files) has it; and a program that ends in any of its handlers |
