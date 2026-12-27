# The device's files of a session

What `TelemetrySession.files` gives a program ([TelemetryFiles.hpp](../../lib/qml/Telemetry/TelemetryFiles.hpp)), and the two panels over it, over the
installed packages: two pumps, one of them with another firmware too, two that do not say who they are, and a thermostat with a day's work of
files, at one address on localhost. No board, and no window on the desktop.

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

[`panels.cpp`](panels.cpp) has `TelemetryFilesPanel` and `TelemetryFileTabs` in windows. `TELEMETRY_SHOTS=<folder>` keeps their pictures.

| Scenario | It holds |
| --- | --- |
| `panel-one-file` | the tab with the mark, the file that is shown, the one with the keys and the one chosen in the list are one, after every way to change the tab, from each of the eight kinds of file |
| `panel-lines` | the two bare lines in a row, a grid, a split view, a column and an `Item`, from 1,200 to 300 px and back: the list is there once and only once, with what was chosen and folded in it |
| `panel-copies`, `panel-days`, `panel-followed` | the device's file beside a changed copy, *Replace your copy…* and *Cancel*, five files at once, the bytes on the disk after each; a copy of yesterday; one that another program changes |
| `panel-queue`, `panel-awaited` | a file that waits, for others, for the device to say who it is, for a folder; *Cancel* and *Cancel all* |
| `panel-downloads`, `panel-failed` | one file and several, what is asked first, never among the copies; a reason and how often it was tried |
| `panel-menus`, `panel-keys`, `panel-folded` | a menu whose row or tab goes; the keys, also beside a window's own; the list on one line |
| `panel-unset`, `panel-few` | a line without `files`; no files of the firmware's own, no connection, one panel alone, a low window, a window with tools of its own |
| `panel-narrow`, `panel-large`, `panel-longer`, `panel-wide` | every state at 320, 520 and 1,200 px, in letters of 13 pt and in words 40 % longer: nothing that says why or can be pressed is cut, and no word lies over another |
| `panel-in-basic`, `panel-in-fusion` | a program in a style of Qt's, on a light desktop |
