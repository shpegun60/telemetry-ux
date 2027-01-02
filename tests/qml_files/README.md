# The device's files of a session

What `TelemetrySession.files` gives a program ([TelemetryFiles.hpp](../../lib/qml/Telemetry/TelemetryFiles.hpp)), and the two panels over it, over the
installed packages: two pumps, one of them with another firmware too, two that do not say who they are, and a thermostat with a day's work of
files, at one address on localhost; and a store whose files can be written, which does wrong on purpose. No board, and no window on the desktop.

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
| `copies-tab`, `copies-edits` | in its tab and saved; with more edits not saved |
| `copies-unknown` | and nobody knows what the device had |
| `copies-nameless` | and the device does not say who it is |

**The second: nothing goes to the device that a person did not order.** [`writes.cpp`](writes.cpp) counts every byte that a file of the device receives, and compares after each step what the device
holds, the copy, and what was kept of the device's.

| Scenario | It holds |
| --- | --- |
| `write` | asked each time, and written after *Write* alone; about other bytes by then, asked anew; edits go along; each reason why not; nobody there to ask |
| `write-over` | a colleague changed the file there: nothing goes; from the problem and from Transfers a press asks; what the device has cannot be kept: nothing goes |
| `write-cut` | the line cut at every place, a refusal at the first piece and later, a device that cannot keep it, one that starts anew: what is said, that nothing goes by itself, and both ways on |
| `write-moved`, `write-held`, `write-same` | after the answer and before the first byte: the folder of the copies is another one, the program has a reason of its own, another tool writes into the copy. What the device had is kept or nothing goes; what goes is what was asked about |
| `write-ends`, `write-ignored` | cut, closed or cancelled at 75 moments: where the device's file is part old, part new, that is said and stays; a device that says it has taken the file, and has not |
| `write-figures`, `write-way-back`, `write-tidied`, `write-raced` | what a colleague has made of the figures of two of ours is his; what the device had can go back where the copy cannot go; Transfers are tidied, and nothing of it is forgotten; a copy is opened while the old file goes back |
| `twins`, `panel-twins` | a device with `/cfg/plan.csv` and `/old/plan.csv`: whatever is said of one of them, in the log, the problems, the questions, the rows of Transfers, the titles and by a screen reader, says which; also while another device is there |
| `write-settled`, `write-waiting` | a row of Transfers gives way to the next try of its file, and what is tidied away stands nowhere else; several ends at once, of two kinds: one question at a time, each file asked about once whichever row is pressed, the connection gone with one waiting, and an answer that holds after the tab was closed, the list tidied, changes locked for a while |
| `write-refused` | a way on that is pressed in a list ends in a question, in something that begins, or in a sentence: no connection, another device, changes locked; both ways of a problem, and the row |
| `write-elsewhere` | stopped part way, and the device's folder is another one: another name, another `files.folder`, another port of one without an ID. What it had goes back from where it was kept, and where it cannot it is said why |
| `write-back`, `write-anew`, `write-colleague` | what goes on after a put back that did not end well, after a new order, and after a colleague was at it: what goes back is what the last write replaced |
| `write-back-again`, `panel-earlier` | what is kept is the copy again, by its values, and not sent; Undo; over edits; of another device; each reason why not. The line after the device has forgotten a write, the list from both menus, narrow |
| `write-orders` | 40 runs of 30 events, two devices of one kind at one address, which get other names, and folders elsewhere: no byte without an answer, what was replaced is on this computer, a file that is part old, part new is among the problems, what ended well is what was asked about, and what is put back is what the last write had replaced. `TELEMETRY_SEEDS`, `TELEMETRY_SEED` as for `orders`; `TELEMETRY_LOOKS=3` waits after every third trouble for what is read by itself |
| `look`, `panel-look` | cut, and the same device there again: its file is read by itself, and each of the answers, with its ways on; nothing is written, asked or opened by that, and the keys stay |
| `look-named` | two boards of one kind are called otherwise on this computer meanwhile: each line and the question have the name of now, and what is said once has the ID |
| `look-not` | not without an ID, not of another device, not a third time, not where it takes more than ten seconds or a piece of it 0.3 s; stopped by whatever a person opens, and by *Cancel* |
| `look-goodbye` | the session taken away by whoever hears of it, while the file is read and as it is judged |
| `look-readers` | twelve ways to read values, the library's and the program's own, there before the connection or begun in the middle: counted at the other end of the line, no piece of the file is asked for while one of them reads. Where nobody does it is read |
| `look-late` | a line that is slower than before the write, or stops answering: the button, or ten seconds and no more; a file that the device never keeps |
| `look-busy` | the device says not now: it is asked again until it has an answer, or for ten seconds, and then a person is |
| `look-times` | what that button says, by answers of given times: a time that holds, what it took before the write, or none. No clock is asked |
| `disk-later`, `disk-first`, `disk-refuses`, `disk-ends` | what is kept on this computer while the disk is busy: this thread waits for none of it, what is known is known at once, no byte goes to the device before the old file is on the disk, whatever comes meanwhile; a disk that refuses; a program that ends in that moment, 96 times in six ways: all of it is there, and none stands. One that did would be ended by the check |
| `copy-kept` | *Make it your copy*: what a person had there and never sent is kept, once; and one is taken as its tab shows it |
| `folder-beside` | a person's copy of the device's folder beside it, and the device gets another name |
| `write-other` | another device at that address, and one that says no ID |
| `write-goodbye` | the session taken away by whoever hears of a write, at each step |

[`recorder.cpp`](recorder.cpp) is of a recorder, and here because there is a line that can be held up: `record-late`, every third answer comes late, and the reading after it is recorded too; `record-changes`, another pace, list or file, a pause, a break in the middle
of a recording: what comes after is recorded as it is wanted then.

[`main.cpp`](main.cpp) has the rest:

| Scenario | It holds |
| --- | --- |
| `asleep` | a session whose files nobody uses sends as many bytes as a connection made by hand, and makes no folder |
| `nothing-kept` | `folder: ""` writes nothing anywhere, whatever is called, but a download, where it is told to |
| `place` | where the copies go, and that nothing is made before the device has said who it is |
| `versions` | the device's file beside a changed copy: three readings with one change keep two; what is edited there, and what changes while it is read |
| `questions`, `behind` | one question at a time, what waits behind it, answers that come too late or for something else, a device that goes meanwhile, and nobody there to ask |
| `downloads` | one file and several, what is there already, never onto a copy whatever it is called, a file that is open, the lines in the log, two files of one name |
| `failures` | a failure is a problem with *Try again* until it went well or its row is cleared; on another connection it says so |
| `lock` | the session's `allowChanges` reaches the writes in Transfers |
| `turns` | what is opened goes before the downloads that wait, and says what it waits for |
| `firmware` | the old firmware's descriptor is kept, once |
| `programs` | over a program's own connection and log, of its log only the problems are ours |
| `written`, `page`, `goodbye` | as a program in QML writes it; the question as [the page](../../doc/QmlElements.md#the-devices-files) has it; and a program that ends in any of its handlers |

[`orders.cpp`](orders.cpp) does the same by chance, with what the pairs leave out: two windows over one folder, a rename, two folders and
none, the folder taken away and put back, downloads over files of a person's. Every byte somebody wrote has a mark of its own, and after each event it is
looked for.

| Scenario | It holds |
| --- | --- |
| `orders` | 60 runs of 60 events. `TELEMETRY_SEEDS=2000` tries more, `TELEMETRY_SEED=77` with `TELEMETRY_SEEDS=1` one again; a loss prints what led to it |
| `killed` | a program that reads is ended by force 40 times (`TELEMETRY_KILLS`): each changed version is still there |

[`edges.cpp`](edges.cpp) has what the review of these files found, each as it was found:

| Scenario | It holds |
| --- | --- |
| `answer-holds` | an answer is for the files as they were when it was asked: what is changed or comes after it stays, when a download is tried again too |
| `next-question`, `left-alone` | the dialog of [the page](../../doc/QmlElements.md#the-files-without-a-panel) shows the second question; whoever asked is gone, and it is said |
| `folder-moves`, `new-name`, `junction` | nothing comes into a folder that is no longer the copies'; one folder for a device whatever its name; a place among the copies by any way there |
| `same-time`, `edits-stay` | a copy changed by a tool that keeps its time; edits given up for a file that did not come are still in the tab |
| `just-then` | somebody writes into a copy the moment it comes, or while it is read once more, at 60 different moments; one that has it open; one that writes when it was looked at already |
| `tried-there` | a file of one device is not tried again on another one |
| `ends-there`, `version-said` | the session ends in a handler of its list; the log says where a version is kept |

[`panels.cpp`](panels.cpp) has `TelemetryFilesPanel` and `TelemetryFilesTabs` in windows. `TELEMETRY_SHOTS=<folder>` keeps their pictures.

| Scenario | It holds |
| --- | --- |
| `panel-one-file` | the tab with the mark, the file that is shown, the one with the keys and the one chosen in the list are one, after every way to change the tab, from each of the eight kinds of file |
| `panel-lines` | the two bare lines in a row, a grid, a split view, a column and an `Item`, from 1,200 to 300 px and back: the list is there once and only once, with what was chosen and folded in it |
| `panel-copies`, `panel-days`, `panel-followed` | the device's file beside a changed copy, *Replace your copy…* and *Cancel*, five files at once, the bytes on the disk after each; a copy of yesterday; one that another program changes |
| `panel-queue`, `panel-awaited` | a file that waits, for others, for the device to say who it is, for a folder; *Cancel* and *Cancel all* |
| `panel-downloads`, `panel-failed` | one file and several, what is asked first, never among the copies; a reason and how often it was tried |
| `panel-write` | no word of writing where the program does not change the device; the button and why it is off, the question by values, and after a stop and a colleague's change; narrow |
| `panel-edits`, `panel-own-undo`, `panel-own-write` | *Edit*, *Save*, *Discard*, *Restore* and Undo, on the line and in the menus, no two on one letter; Ctrl+S never downloads over edits; what is kept is only looked at; a window with an Undo of its own, and one that writes by itself ([`leaving.cpp`](leaving.cpp)) |
| `panel-written` | after a write *Edit* has ended, and the first Undo says that the device keeps it |
| `panel-asks-alone` | the question in a window without the panels, beside a program's own dialogs for the other kinds, and with a panel that asks too: one question, in a window that takes its kind, also as one follows the other; a kind that nobody takes is said and holds up nothing; a toolbar of the window's own |
| `panel-leaves`, `panel-leaves-one` | a window that closes over edits, each answer and the file after it, one that cannot be saved, `Qt.quit()`, `mayClose()`; two windows, two devices |
| `panel-leaves-gone` | what a panel has shown is asked about too when it shows another session's files, or none, or its page is unloaded |
| `panel-two-devices` | two devices of one kind, the same file of both open: neither the button, nor the menu, the list or the line over it takes the one for the other, and the question tells them apart |
| `panel-leaves-writing` | the program ends in the middle of a write: to wait, to stay, to close now, and one that is cut or refused while it is waited for |
| `panel-other-device` | two pumps of one kind at one address, the same file of both open: with the one's in front the other's copy and the other's list are left alone |
| `panel-menus`, `panel-keys`, `panel-folded` | a menu whose row or tab goes; the keys, also beside a window's own; the list on one line |
| `panel-unset`, `panel-few` | a line without `files`; no files of the firmware's own, no connection, one panel alone, a low window, a window with tools of its own |
| `panel-narrow`, `panel-large`, `panel-longer`, `panel-wide` | every state at 320, 520 and 1,200 px, in letters of 13 pt and in words 40 % longer: nothing that says why or can be pressed is cut, and no word lies over another |
| `panel-in-basic`, `panel-in-fusion` | a program in a style of Qt's, on a light desktop |
