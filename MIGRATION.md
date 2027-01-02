# Migration

What changes for a user of the library, from 1.0.0 on. The changes before it, and the
provenance of the sources, are in [doc/History.md](doc/History.md).

## What may still change

The API is frozen, but for what is so new that nobody has worked with it. Its comment says "May still change.", and
[`api/unfrozen.txt`](api/unfrozen.txt) names it. You may use it like the rest. A later version of the same major number, `1.9.0`
for one, may rename it, change it or take it away; this file then says what to write instead. Everything else keeps
its promise. Once the comment no longer says so, the thing is frozen like the rest and stays so.

## Not released yet, after 1.17.0, with an SDK that has a question before a Command (1.8.0)

Compatible: an application changes nothing. All that is new *may still change*.

- **A Command that asks now, and decimals, in the table of a refused firmware:** "system/Restart asks before it runs now", in the warning
  colour, for a button of your program runs it with nobody asked until you change it; the build shows where. Of decimals there is nothing to
  do. In `changes` and in C++ `descriptionRows()` `what` is `"ask"` and `"decimals"`.
- **Numbers are shown with as many decimals as the firmware says** ([how](doc/QmlElements.md#how-many-decimals)): in the rows of the Watchlist and of the Device tree, in Details, in the Batch, in the chips of
  the Plot and its *Measure*, with the whole number in the tooltip and in the editor. **`TelemetryField.text` is rounded so, too; `value` is whole.** A program that takes a number out of `text` takes it from `value`. Of a device that says nothing of
  decimals nothing changes. In C++ the roles that have been there stay whole, and each has one beside it, empty where nothing is rounded: `WatchlistModel::RoundedTextRole` (`roundedText`) and
  `EndpointModel::PreviewRoundedRole` (`previewRounded`), `ValueModel::RoundedRole` and `SummaryRoundedRole` (`rounded`, `summaryRounded`), `BatchListModel::RoundedRole` (`rounded`). A
  Watchlist of your own may have `roundedText`, and a backend for Details or the Batch `rounded`. The Plot's readings are told with `WatchTraces::setDecimals()`, and `ShownValue` has `rounded` at its end.
- **Min, Max and Mean of the Watchlist stand under their titles.** They stood aside of them by the width of *Value*. Min and Max have the decimals of the value, Mean one more.
- **Details asks before a Command or a Service that the firmware wants a person asked about** ([how](doc/QmlElements.md#a-question-before-a-command)): "Run Reset on Pump 3?",
  with the device's own sentence. Where the same may have run already it is one question with both reasons. *Cancel* has the keys; its button is called *Run* now, and was *Send
  again*. `executeCommand()` and `callService()` ask nobody, as ever.
- **After *Run* exactly that goes which was asked about, on the device that was named, or nothing.** So it is for the question that was there before, too, about what may have run already. Where the Batch, the values, what is picked, the connection or the
  panel's `provider` is another one by then, or changes are locked, the question goes and the panel says why: "Not run: the Batch changed while it was asked about." The question, and the one before a file is replaced or written, takes no press for as long as a double click takes: a check of your own that
  presses *Run* at once waits `mouseDoubleClickInterval` first.
- **The Batch asks once before it starts**, about every Command and Service in it that asks, by *Execute Batch* and by *Execute from* alike; `executeBatch()` and
  `executeBatchFrom()` ask nobody.
- **A button of your own asks with `press()`**: `onClicked: reset.press()` of a `TelemetryCommand` or a `TelemetryService` asks with the same dialog, also when the last one may
  have run already, and then sends ([how](doc/QmlElements.md#telemetrycommand-and-telemetryservice)). `askText` is the device's sentence, for a dialog of your own. `execute()` and `call()`
  ask nobody, as ever.
- **The browser's Configurator asks, too**, before *Execute*, *Call* and *Execute Batch*, and holds to the same: what was asked about, or nothing, and no press in the first half second. A provider of your own says what with `ask: { text }` in its endpoints and its Batch's
  items; without it nobody is asked. `requestRevision` in its state and in those items is another number each time the values that go are set. The calls of a provider ask nobody.
- A backend of your own for Details or for the Batch may have `question()` in its `CallActions` and its `BatchList`; one that has `repeatWords()` alone is asked with those, as
  before. Its `on` and `goes` say over which connection and what exactly would go, for the panel to hold to; without them it goes by the words and by the object that it asked. In C++ they are `callQuestion()` and `batchQuestion()` of the provider. The words that you give to `setUnanswered()` have no question at their end any more: the library adds it where one is needed.

## 1.17.0, with SDK 1.7.0 (January 2027)

Compatible: an application changes nothing. All that is new *may still change*.

- **A serial line that loses an answer now and then is no break any more.** That is SDK 1.7.0: a reading is asked for again, and the value comes some hundred milliseconds later. Where the same one is lost three times the bar, the log and the problems say that the line is to blame: "The line
  on COM6 loses answers: a value was asked for three times and did not arrive. A shorter or a shielded cable helps, or a lower baud rate." How many were lost so far stands at the bar's words on hover, `connection.lostAnswers` in a program of yours. Firmware that you have stays as it is.
- **A serial device that answers nothing any more while the Watchlist, the Plot or an element reads it is given up after 10 s**, where it took 30. A getter that takes longer than 10 s ends the connection then; a read with a limit of your own is waited for.

- **Which of two boards, wherever one is named.** A name that is the firmware's, or that two devices have, has its sign beside it now in these places too: the list of the last devices under the address, "Looking for NUCLEO-H7S3L8 1D003F0012…3333 on COM6…", the
  question before a file is written, and the device's line in Files. A check of your own that compares those words whole has to expect it.
- **The list of the ports says who was there last:** "Pump 3 was here, 14:20" at the end of the row. Never that it is there, for that is known once it is connected. It is kept with the other settings of the bar.
- **The history's list of runs says whose each is** where a file has runs of more than one device: a heading for each, and "Today 14:20 · Pump 3" on the button. In `runs` an entry has `device` and `whose`, in C++ `HistoryRun::sourceId`.
  A `RecordedTraces` of your own may name the devices it knows (`setKnownDevices()`) and the recordings beside its file (`setBeside()`, `openBeside()`). To look at many of them use `HistoryRequest::once`: each file is let go with its answer, and no `-wal` or `-shm`
  stays beside one that has been closed.
- `Device.calledAll([{ id, name, keeps }])` says what each of these is called now, for a list of your own, and a row of `ChoiceField` may have a `note` at its end.
- **A name that turns the text after it round is refused** (U+202E and its like), and such a mark in a device's own name is left out where it is shown: the ID beside it read backwards.
- **The list of names that another program holds is read again beside the window's work.** Its second tries held the window for 45 ms, once a second, for up to 40 s.
- **The file of a Modbus map is called as the device is, in every script:** of "Насос 3" the name offered was "3-modbus-….xlsx". With the sign for one of two boards of one kind.
- **It builds with the SDK that comes after 1.6.0 too**, which knows more kinds of change in a description. One that this library does not know is `"other"`, with the SDK's words for it and `advice` `""`.
- **The thermostat of *Your device in 15 minutes*** takes its plan in order: a piece of the file counts only where the one before it ended. One that came alone counted too, and made a plan of two halves. The file has two digits after the point now, so what is read and written back changes nothing.

## 1.16.0, with SDK 1.6.0 (January 2027)

**Look at this if your program makes a path of `question.name`, or of the `NameRole` of `DeviceFileTransfers`, or compares them with a file's name:** of a device that has two files of one name they are the whole path now, "/cfg/plan.csv", for they are
what a sentence calls the file. Take `path` or `PathRole` for the file itself, and the last part of that for a name on this computer.

Otherwise compatible: an application changes nothing. All that is new *may still change*.

- **A device has the name you give it, also one that keeps none**, as the boards of the SDK's examples, whose name is in their firmware and the same in each. Given once in the universal client, *Device › Rename the device…*,
  it is there in every program of yours on this computer, without a line: in the log, in the panels' words, in "Looking for Pump 3 on COM6…" and "Connected to Pump 3". One that is connected just then has it from its next connection on.
  For a title of your own write `Device.shownName`, as a program has it that is created from now on; `Device.deviceName` stays what the device says. A device that keeps its name is called by that one, on every computer.
  A name belongs to the device's ID and decides nothing: without an ID there is none, and which device it is its whole ID alone says, as before. It is on this computer only, in one file, written when somebody presses *Rename*,
  and never on the wire. A program that you give away finds none there and says what the device says.
- **The sign of a device**, `Device.device.sign`: its ID for the eye, "1D003F0012…3333", to stand beside `shownName` where that does not tell which one it is, for it is the firmware's or another one's too; `""` where it does.
- In C++ `<Telemetry/UX/DeviceNames.hpp>` is the list of names, for a dialog of your own, and `<Telemetry/UX/DeviceHere.hpp>` who a connection's device is, with what it is called.
  In a check of your own set `TELEMETRY_DEVICE_NAMES` to another file: the list is its person's.
- A line that stays among the problems is called as its device is called now: when names change, no line goes on naming what is another board by then. Where another one that is there has the same name, the ID stands beside it.
- **The third run that is chosen offers all its values, and nothing of the program's memory is damaged by it.** Since 1.13.0, in `TelemetryHistoryPanel` and `TelemetryHistoryPlot` as in the universal client's Trend: in a file with more values than are read
  at once, a run was chosen, another one and then a third, and of that one only the values of its last part were offered in *+ Value*. What its other parts had, before a break or a changed list, was missing. The program also wrote into memory that it had given away,
  and could crash by it, on Windows and on Linux; what was seen was a crash as it ended. Recordings are whole: this was only in what is shown of them.
- **The table of a refused firmware says where a new member of a struct stands,** and one that is gone: "f32, before hold". C++ that writes the struct in braces still compiles with one more in its
  middle, and its numbers go into other members; the row stood among what needs nothing. Now it has the warning colour and says what to do: "Where C++ writes the struct in braces, add a number for it before that of "hold"". A member that only has
  another name moves none and does not warn. In `changes` and in C++ `descriptionRows()` it is `standsBefore`, and `weight` is `"misleads"` for such a new one.
- **Two files of one name are told apart by their paths** wherever a sentence names one: "/config/events.csv: the device could not read it", "/cfg/plan.csv is part old, part new". Of a device with `/cfg/plan.csv` and `/old/plan.csv` the question, the
  problem, the log and the row in Transfers said "plan.csv" of both. One that has its name for itself is called by that, as before. For sentences of your own: `files.called(path)`, `DeviceFilesModel::called()`, and `FileContent.called` for an open file, which has it from
  `OpenFiles::setCalledLookup()` (*may still change*).
- **Two sources that say the same have a line each in the log:** "Stuck" of two valves, posted with `join`, was one line under the first, "Stuck 6 times".
- **Two files whose names differ in capitals alone are two where the disk has two:** in a folder of Windows, or on a volume of macOS, that keeps them apart, opening `Settings.csv` showed the tab of `settings.csv`. So a folder `Devices` beside `devices`
  is not taken for the one with the copies there.

## 1.15.0, with SDK 1.6.0 (January 2027)

Compatible: an application changes nothing. All that is new *may still change*.

- **A copy that you changed goes back to the device**, where the session says `allowChanges: true`: *Write to the device…* beside *Download* on the open file's line and in the menus. It asks each time, with
  how many bytes are different, to whom it goes, and what is not known of a device without an ID. The device's file is looked at first; what it has then is kept on this computer, in `device versions`, before the first byte goes, and the question says how many of them there are and what they take
  (`files.keptFiles()`); what was written is read back. Without `allowChanges` nothing is there, and no word of it. **A program that has the two panels and
  `allowChanges: true` already has the button by itself.**
  - **When it does not end well** that is said with whose it is and where, and it stays among the problems until the file is written whole. After a cut in the middle: *Write again*, or *Put back what it had*. Where somebody changed the
    file on the device meanwhile: *Open the device's file*, *Write anyway*. Nothing goes again by itself.
  - **After a cut the program looks what the device was left with**, once the same device is there again, known by its ID: it reads that one file, by itself only when nothing is polled or recorded and otherwise at the press of a button, and says what it has: your copy, what it had before, part of each, or something else.
    It writes nothing by that. [Its bounds](doc/QmlElements.md#what-a-cut-has-left-on-the-device). For a window of your own: `files.troubleOf(copy)` and `goOn(id, way)`; a problem can have a second way, `ProblemsModel.offerAlso()` and `also()`.
  - In C++ and QML: `files.write("/cfg/settings.csv")`, `whyNotWrite(path)`, `writeAgain(id)`, `writeBlocked` for a reason of the program's own, `writes`; `question.what` is `"write"`, and its answers are `TelemetryFiles.Write` and
    `PutBack`. A program that asks with a window of its own and does not know that kind yet writes nothing: any other answer is *Cancel*. `refused(why, copy)` says why a way on that was pressed in a list came to nothing.
  - **`TelemetryFilesQuestion { files: Device.files }`** asks in a window without the panels, or with `questionsShown: false`; `kinds: ["write"]` leaves the others to the program's own dialogs. For a toolbar of the program's own: `tabs.write()` and `tabs.whyNotWrite`.
  - After a write *Edit* ends, and the first *Undo* in the file says that the device keeps what was written (`FileViewer.undoNoted`).
  - Tried on a NUCLEO over its serial port: a write cut, the board started anew in the middle of it, no room on it, and a recording beside a write, which left no answer out. A real memory card was not tried.
- **A copy can be changed in its tab**, where the session allows changes: *Edit* and *Save* on its line, *Discard*, *Restore the device's version* and *Undo* in the menu, Ctrl+Z, and the letters `rws` in the list. Ctrl+S saves the edits, and downloads only a
  file without any. `takesUndoKey: false` is for a window with an `UndoRouter`; `toolsShown: false` says it too.
- **What is kept can be the copy again:** *Earlier versions…* in the menus of a file lists them, and *Make it your copy* over one is an edit that *Undo* takes back: [what is kept of before](doc/QmlElements.md#what-is-kept-of-before). What a device has forgotten at its restart had to be brought back by hand from
  `your versions`. What your copy was until then goes there too, where the device never had it. In C++ and QML `files.versionsOf(file)` and `files.takeBack(file)`; `FileViewer` has `earlierOffered`, `earlierRequested()` and `menuOpening()`, `FileContent::takeBytes()` takes other bytes as one step.
- **A window with the panels asks before it closes** over edits that are not saved, and when the program would end in the middle of a write: [what is asked](doc/QmlElements.md#a-copy-changed-in-its-tab). A program needs no line for it; one that asks by itself says
  `questionsShown: false`. New are `TelemetryFilesTabs.mayClose(then)`, `TelemetryFiles.writing`, and `LeaveGuard`, which holds a window or the end of a program for a question of any kind.
- **A cell in which you type stays open when something else changes the device.** It closed in the middle of a number: of 1234 the 12 stood as an edit, and the 34 went nowhere. Now it takes every key, however often a program or another panel
  writes, and "The device holds 2500 Hz" stands under it. What you typed stands also where the device's value comes to it and goes on, and *Enter* leaves the cell whatever others do. The Field is read again meanwhile, so the
  other values are the device's, and what you typed is sent over those. A cell in which nothing is typed yet has the new value.
  The arguments of a Command stay as they are, and the line says that something else has changed the device since. A backend of a program's own hears `overtaken()` of its panel and need not do anything; one that keeps the cell
  open as well answers with `stayOpen(row, text)`, and has `rereads`, `takeBackText(index, text)` and the role `deviceText` for it (*may still change*).
- **A break of a recording is as long as nothing came.** It was counted from the last request, also from one that came back without a value: of a device that stopped answering, whose connection is given up after half a minute, the list said
  "1.9 s, no connection" for a hole of 34, and after a night that cost the connection "0 s". Now it is counted, and its band drawn, from the last answer to the next one, in recordings that are there already too. An answer in which the device refuses each single value is one all the same. In code it is
  `HistoryRun::firstValueNs` and `lastValueNs` (*may still change*).
- **A program that calls `exit()` ends, and its recording is whole.** In the first tenth of a second of its first recording, or of reading one, it could stand for ever on Windows: one end of a hundred there. A return from `main()` and
  `Qt.quit()` never had that. The thread is told to end now and waited for, ten seconds at the most, so what was read before is in the file. What it needs the first time is made before it begins, which takes 4 ms, once.
- `FileViewer` has `undoOffered`, `edited` and `undo(back)`; its own *Edit* and *Save* go into the `⋯` menu where the row is too short. `DeviceFilesPanel.accessOffered` gives a `quiet` list the letters. In the menu of a file *Restore*, *Discard* and *Wrap lines* have
  letters of their own now: T, I and L.
- Of several folders with one device's ID the one with the shortest name is the program's: a person's "A copy of Store [S-0001]" was taken for it once the device had another name.
- *Restore the device's version* shows the file as it is then in the table, the text and a codec's view too, not in the bytes alone.
- What is kept in `device versions` and `your versions` can no longer be edited in a tab: only the latest could not before. And where the session allows no changes *Edit bytes* is gone from the bytes' own menu in the tabs (`HexPane.editOffered`): a copy could be changed there that could go nowhere.
- A question, a problem and the Log name two devices of one name with their IDs: "Store, ID S-0002".
- `OpenFiles::open()` of a file that is open already shows that tab, whether it is opened as the device's or as one of this computer: there were two tabs of one file, with two sets of edits. However its place is written, in capitals on Windows and macOS, with `\` or through `..`, it is one file, for `rowOf()` too. `modifiedNames()` tells two files of one name apart by their folder.
- **In Transfers and among the problems *Write anyway*, *Write again* and *Try again* of a write ask**, where they wrote at one press; so they do in a `DeviceTransfersPanel` of the program's own over `files.transfers`. A host with models of its own keeps `writeAgainRequested()`.
- **A write or a read-back that its connection has ended no longer says "cancelled"**, which nobody has done: "the connection was lost", or "has ended", and the row is *Failed*. In a client that is seen as well.
- `DeviceFileTransfers::setBeforeWrite()`: a host hears what the device has before it goes, and may keep it, or stop the write; `setWriteAgain()`: it takes *Write again* of its uploads and asks; `uploadBytes()` sends bytes that the host has read. `FileViewer` has `writeOffered`, `writeBlocked` and `writeRequested()`.

## 1.14.0, with SDK 1.5.0 (January 2027)

Compatible: an application changes nothing, but where something else changes the device while what was typed in its provider has not been sent. That is not dropped any more:

- A Field is read again with `refresh()`: what was typed stands over the values of that read, and `editing()` is true. `cancelEdit()` leaves what the device holds.
- The same Command or Service is picked again: `executeCommand()` and `callService()` send nothing and are false as long as the arguments typed before wait and nothing else was typed.
  For a call as it starts write `provider.dropTyped()` first, and `provider.useTyped()` for one with those arguments.

What is new:

- **The time under a plot is a clock's on the wall, also over the day the clocks change.** All of an axis had the distance from UTC of its right end: in a recording
  from 24 to 26 October 2026 "12:00" of the first day stood at 13:00, and its day began at 01:00, an hour beside the cursor, which was right. Each mark has the distance of
  its own time now. In the night of March 02:00 is not there, in that of October it is there twice, and a day's name leads to the day from midnight to midnight. The tip of the axis
  says the distance at the time in view, "UTC+02:00, then UTC+01:00" over the change; it was that of today. In a saved table nothing
  changed: its time was a clock's all along, and the seconds since the start beside it tell the two 02:30 of that night apart.
- **What you typed stays yours when something else changes the device.** A Batch, or a Command from another place, took the arguments typed for a Command or a Service without a word, and
  a Field's edit, not applied, stood in the table like a value that was read. *Details* says it now: "Typed and not sent: (2000, 7) · something else has changed the device since", with *Put it in*, and of an edit
  "Read, then Apply": it waits for that read and stands over what the device holds.
  Where a cell is open with what is no value, 70000 of 1 to 50000, the text is said under it, as when the connection ends.
- ***Leave it out*, beside *Put it in*.** What was typed before a break, on a device that does not say which one it is, went only by being put in or by another value. Left out it is in the Log, and the
  Command is as it starts. In code it is `dropTyped()` of `EndpointDetails` and of the provider (*may still change*).
- ***+ Value* of what was recorded finds as the Device tree does:** `metrology / harm.H3` finds `metrology/harmonics/phaseA/H3`, where it looked for the text as it stood. The best match is
  first, and a group's name still means the values in it. For a list of a program's own it is `PathFind.rows(paths, text)` of `Telemetry.UX` (*may still change*).
- **A recorder keeps the reading after a late one.** When a reading came late, for the line was taken by a file or a Command for example, `TelemetryRecorder` could leave out the one after it, in every release
  from 1.0.0 to 1.13.0; on the screen and on a live plot it was there. It concerned quick paces. Each reading is kept when it is due now, and a late one does not put off the next. Recordings that are made already keep
  their gaps. Another `interval` counts from the moment in which it is set. The universal client has a recorder of its own and is not concerned.
- **A time in which nothing came is a break of a recording**, though the connection stood: the computer slept, or the program stood still. It was a straight line on the graph. Longer than five seconds and than three
  readings are apart it has its band and its entry in the list now, "nothing came", and the line ends where it begins. Only what is known makes a break: an answer that takes long, up to the 30 s that a request has, is the
  pace of the device and its line, and no silence; nor is it one when the program or the computer stands still for less than those 30 s while a request is on its way. Nor have values one that the device sends only when they change, for nobody knows when the next one is due (`WatchFrame::periodMs` is -1 there, *may still change*).
  Recordings that are there stay as they are, and older programs read the new ones, without the reason. A recorder of a program's own has the rule in `RecordingPace` (*may still change*).
- **A name typed in haste finds the nearest one, where nothing is found:** `mtrspd` lists `motor/Speed` under the word *Similar*, in the "+ Add" rows of the Watchlist, the Batch and the Plot and in *+ Value* of what was recorded.
  The letters stand in the name in their order; those that begin a part of the path or a word in a name count more, and so do letters side by side. Similar rows never stand beside found ones, and neither Enter
  nor Tab takes one that you have not gone to. The Device tree finds as before and offers the nearest one as a link. In code it is `PathFind.nearest(names, text)`, and `similar` of a `PathCompletion` (*may still change*).
- After a break a Command that had no answer said "Not executed yet" on a device without an ID, while Problems said that it may have run. Both say the same now; and where the device
  holds what was sent, *Details* says that, in place of offering it once more.

## 1.13.0, with SDK 1.5.0 (January 2027)

Compatible: an application changes nothing. All that is new *may still change*.

- **A recording's table has every reading.** *Save values as CSV…* of a long recording wrote what the plot draws, the lowest and highest of each piece of
  time, and said so since 1.9.0. It now writes what the file has, however long it is: in the background, with how far it is and *Cancel*. The
  table is there whole or not at all. It never takes the place of a recording, the one it is made of or another, nor of another SQLite database: such a
  name is refused with the reason, for the live Plot's table too, which took it. Ten million rows took 25 s here, and 5 MiB of memory. Copied values are what is drawn, as before.
  What a table has of a recording is exact now: a 32-bit number is "20.22394" and no longer "20.2239398956299", an integer of 64 bits is whole
  where it was an empty cell, and what is not a number is "nan" or "inf". A break leaves no row.
- **A program writes one too:** `past.saveValues("D:/bench/room.csv")` of a [`TelemetryHistory`](doc/QmlElements.md#recording), whole, of some values or between
  two times, with `saving`, `cancelSaving()` and `finished(file, problem)`. In C++, without QML, it is
  [`HistoryReader::write()`](lib/recording/README.md).
- **A run goes on after the recorder had to stop.** The disk full, the file held by another program or not to be written: when it can write again
  it began another run, and the night so far was the second row of the list, "ended unexpectedly". It is the same run now, whole on the plot with the
  hole in it, and the file has the reason. `TelemetryRecorder` says since when (`stoppedUtcMs`: the last reading that is in the file), why (`stopReason`) and what
  to do (`stopAdvice`); `problem` is that sentence, "The disk is full.", where it had SQLite's own words and the path. The session's log has it as a
  problem for as long as it lasts, with no plot on show too. `saved` goes on counting.
- **A device that says no ID** is taken for the one from before a break at the same address and with the same description, as before, and it is said
  now where the break is, in the list and on the plot: "no connection; the device says no ID, so it may be another one since". At another address it is
  another run; the description alone decided that. So is each connection that a program in C++ opened itself, for nobody has said where to.
  `HistoryRun::maybeAnother` has it from the file, of older recordings too.
- **Other values to record are no break of a run.** `paths` changed while it records made a break "without a reason" of the time to the next reading, and broke
  the lines of the values that were kept. They go on now. Where nothing was recorded for longer than about two readings, by how often it was read there, it is
  a break, and says "other values were chosen"; a hiccup of the computer of a quarter of a second is none. As before, a silence with no change of the values, while the
  device stays connected, is a straight line on the plot, and two rows with their times far apart in the CSV: nothing marks it.
  *+ Value* has every value the run ever recorded, those that are not recorded any more too.
- **The device is looked for again by itself while something is recorded:** `TelemetrySession { reconnect: TelemetrySession.WhileRecording }`. After a break the
  session tries again after a pause of 1, 2, 5 and 10 seconds and of 10 from then on, says "Looking for Pump 3 on COM6…" (`lookingFor`) with *Stop looking* in the
  connection bar, and the recording goes on in its run. `Always` does it for every connection, and `reconnectInterval` alone is as it was. In C++, for a program
  that opens its connections itself, it is `LookAgain`.
- **A device that comes and goes has one line in the Log** and not four for each time: "The connection broke off 10 times since 22:14:03, …". The first break has its
  own lines as before. (`SessionProblems::repeats()` says it to a program that writes such lines itself.)
- **A night on Linux is as long as it was.** The steady clock of a recording's times stands still there while the computer sleeps, so whatever was recorded after a sleep
  in the same run was drawn that much too early, and had that time in the CSV. What was slept is added now. On Windows that clock goes on, and nothing changed.
- In C++: `RecordingStore::start()` with the `runId` of a run that is in the file adds a session to it, where it failed; `HistoryRun::reason` says why a session began,
  and `goesOnFrom` that it is no break. `RecordingLimits::openLockedMs` waits for a file that another program holds as it is opened, too.
  `RecordingStop` says of a store that failed why, for the file and in words for a person, as `TelemetryRecorder` does.
  `HistoryRequest::Mode::Values` with session 0 lists every path of a run.
- **What was recorded, as a panel:** `TelemetryHistoryPanel { history: past; paths: ["room/Temperature"] }` is a window for a recording: its runs to
  choose from, any value of them, one of an earlier run laid over this one, a day of a week by a press on its name, every reading as CSV with its rows
  said beforehand, and in words whether the program records, what stopped it and what to do. From 280 px on.
  [The page](doc/YourDeviceIn15Minutes.md#what-was-recorded) has it.
- **The list of runs says more:** where each break was and why (`breaks` of an entry of `runs`), that a run was cut short and until when it was written,
  and that another program is recording it. Such a run grows on the plot as one's own does; it was called "ended unexpectedly".
  Of a file that nobody records here (`TelemetryHistory { file: … }`) what comes into it is seen within five seconds, a run that another program begins
  too; it was looked at once.
- **A step of the plot's cursor by the keys is one that can be seen:** a reading, or as many as take four pixels. In a week it was a reading, some nine presses for a
  pixel. And *Measure* takes no span of 0 s any more: the end put on the reference says what to do instead.
- `TelemetryHistory.size` says how large the file is, `TelemetryHistoryTraces.missing` that there is none. `RecordedTraces` says what of a recording can be
  saved, with its rows (`savings`, `countSavings()`), and saves it (`saveReadings()`).
- **What somebody writes into a copy in the very moment it is read again** was lost: whoever had opened it by then wrote, on Linux and macOS, into a file whose name the new one had taken; on Windows so did one who was quick, and a file that somebody had open could not be read again at all. Where the
  device has the same bytes nothing takes the copy's place any more, and that is nearly every such moment. Where it has others the copy is looked at once more afterwards, and gets its place back. That closes it on Windows; on Linux and macOS a program that had opened the copy before, and writes into it after that look,
  is still not seen.
- **Of two devices of one kind each has its own file**, also where both are open at one path. With the one's own file in front and the other one connected, *Replace your copy…* read the other's file into the other's copy, the list had the other's file chosen, and *Try again* of a file of the one opened the other's.
- **What was written to the device stays a person's change when the file is read again.** A device that forgets it at its restart has the old one then, and the copy was the only one left: read once in between, it was taken for the device's own and replaced. It goes to `your versions` now.
- What cannot be read is said by what it is: "This file is not a recording.", "A newer program recorded this file, …", in `problem` of a
  `TelemetryHistoryPlot` too, where SQLite's or the library's words stood. A `RecordedTraces` of a program's own keeps the words of its `words()`; `setProgramWords()` gives it these, and
  `setWholeRuns()` one entry for a run (`wholeRuns`).
- For a `TracePlot` of a program's own there is, each off by itself: bands that are seen however short they are and say why nothing was recorded (`gapLineColor`
  and `gapWrongColor` of its `view`, `WatchTraces::Pause::why`), days under the graph that are links (`length`, `view.dated`), saving that the host
  offers (`savings`, `savingRequested`), a way out beside a message (`messageLink`), and a line of the host's own under the first (`below`).
- For a `TracePlot` of a program's own that shows a recording: `WatchTraces.saver` says who writes it (`RecordedTraces` does by itself), and
  `saveValuesTo()` then returns when it has begun; what is said comes when it is there. A few readings are waited for, a quarter of a second at most.

## 1.12.0, with SDK 1.5.0 (December 2026)

Compatible: an application changes nothing, but one that takes the first of `SerialLink.ports` as the device's looks at their new order.

- **A window with a serial port no longer stands still** while the port opens, which a driver can take seconds for, nor while the computer's ports are
  listed. A driver that never answers is given up after 8 seconds. `SerialLink.refreshPorts()` has the ports in the next line as before and waits 0.1 s for
  them at most; the bar does not wait at all.
- **A serial port that does not work says why, to a person**: "COM6 is in use by another program. Close it there, then connect again." where "Cannot open serial
  port: Access is denied" or "Serial Descriptor discovery timed out" stood. A device pulled out is said at once.
- **The bar takes what is typed as it is.** COM1 became the COM10 that happened to be there, and 10000 baud 1000000: the lists completed it.
- **The bar puts the only port on USB into its empty field**, once: it is likely the device. Connecting stays the person's, and until somebody has
  typed it, picked it or connected with it the bar does not keep it: with `autoConnect` too the next start does not connect there.
- **A baud rate that was deleted stands in the bar again** once the field is left or *Connect* is pressed: it connected with it while the field was empty.
- **The bar no longer says "Connected to a device without a name" for a moment at every connection**, before the device has said its name: it says
  "Connected" until then. One that has none is "Connected, no name", which fits a bar of 280 pixels.
- **`SerialLink.ports` has those on USB first, then COM9 before COM10**; it was COM10 before COM9. A program that takes the first one has another one perhaps.
  `portDescriptions` has the maker's name in front where the description itself does not say it.
- **After a break any device can be connected.** A connection that ended with a request on its way, as a pulled cable mostly does, held the window to that
  device until the program was started again. `open()`, and with it the bar's *Connect*, now takes whatever device is there. What tries again by itself,
  `reconnectInterval`, goes on where the connection was, and says so when it was given another address meanwhile.
- **A change without an answer is not lost in the Log.** A write, a Command, a Service or items of a Batch whose answer was lost stand in *Problems* with the
  device's name and address, the time and the value: "Pump 3 (COM6), 14:32: room/Limit = 24, the reply was lost; it may have been written". *Put away* takes it out. A
  write leaves by itself once that very device, known by its ID, is back and its value was read again; the Log then has what it is. Nothing is sent again by itself, and
  before the panels send a Command, a Service or a Batch again that may have run on this device, they ask. A program that connects in C++ has it with a
  `TelemetrySession` over its connection. (`problems.count` counts them: a program that shows the count shows more.)
- **The bar has the last eight devices** in a list under the address, by their own names, with where and when; a row fills the fields and connects nothing. The
  list is kept with the bar's `category`. "192.168.1.10:5577", typed or pasted, fills both fields. While a slow device's description comes, the bar says how much
  of it is there: "Connecting… 40 %".
- **The last readings of a recording are in the History plot that follows it.** Stopped, the plot could miss the last ones until the recording was opened
  again: they came into the file a moment after the plot had read it for the last time.
- **A lost connection is a gap in the panels' Plot.** The band "Disconnected 14:32:07" was missing there, and a break of less than two seconds was drawn over as if it had been
  read. The band also says "then another device", or "then perhaps another device" where that does not say which one it is: the same path is another quantity there.
- **A file is saved from the device it was chosen on.** With the files of another session put under `TelemetryFilesPanel` while the window for the place was open, the file of
  the same path was saved from the other device. It is not begun now, and a line says so.
- **For a program that tells a panel's backend apart from this library's:** `ProblemsModel.raiseSaid()`, a problem the Log has a line of already; `CallActions.repeatWords()`, what to
  ask before a call is sent again; `changes` and `why` in `operationOutcome()` and `batchOutcome()`; `setUnanswered()` and `callRepeatWords()` of the provider. *They may still change.*
- **`ChoiceField`** of `Telemetry.UX` is a field to type in with a list beside it that completes nothing. `SerialLink` has `lookForPorts()`, which waits for
  nothing, `portsKnown`, and `likelyPort`, the only one on USB. *They may still change.*

## 1.11.1, with SDK 1.4.0 (December 2026)

**A Debug build of the library on Windows works again.** Built inside a project of one's own (`add_subdirectory`), or as part of the Telemetry client in Qt Creator, 1.10.0 and
1.11.0 ended with "too many sections" and "file too big" at `DynamicConfiguratorProvider.cpp`. Release builds, and the libraries that `Install.bat` puts on the computer, are not concerned:
a program that uses those needs nothing.

## 1.11.0, with SDK 1.4.0 (December 2026)

Compatible: an application changes nothing. All that is new *may still change*.

- **The device's files in a program of your own, with two lines:** `TelemetryFilesPanel { files: Device.files }` is the list, with *Download…*, and
  `TelemetryFilesTabs { files: Device.files }` beside it has a tab for each file that is opened: [the device's files](doc/QmlElements.md#the-devices-files). They need no width
  and no height, and in a narrow window the list becomes the first of the tabs by itself. Nothing there changes the device. A new project has them on its page
  *Files*, and asks for 1.11 or newer therefore; a project that is there already goes on asking for what it asked for.
  - **In a window with a toolbar, menus, keys and questions of its own** the tabs leave them to it and are led from there: `toolsShown`, `takesTabKeys` and `questionsShown`, `show(file)`,
    `close(files)`, `step(by)`, `viewers()`. The Telemetry client's Viewer is one. `FileViewer.programShown: false` takes *Your own Qt program…* away.
- **A session has them**, `TelemetrySession.files`, in QML and in C++, with the models `list`, `transfers` and `opened` for `DeviceFilesPanel`,
  `DeviceTransfersPanel` and `FileViewer`, which a program had to make in C++ before. Until something of it is used, nothing is asked of the device and no folder is made.
  - `Device.files.download("/logs/events.csv", "D:/bench/today.csv")` saves a file, `downloadInto(paths, folder)` several. How it ended is in the
    session's log; a failure is a problem with *Try again*.
  - `Device.files.open("/cfg/settings.csv")` reads it into a copy on this computer, in the folder of its device inside `folder`: the program's own data
    folder until another is said. `files.folder: ""` keeps nothing.
  - **A copy that was changed is never read over by itself.** The device's file opens beside it, to be looked at and not changed, and a line over it says what is another in
    the copy: "limit: 21.5 on the device, 23 in your copy". An earlier version of it that was another one is kept under the time it was read. `replaceCopy()`, and a download into a folder that has some of the files, wait for an
    answer (`question`, `asked()`, `answer()`); where nothing in the program asks, they are not done, and `problem` says why.
- **A change that was written to the device is not lost with the device's memory.** A device without a save has its old file again after a restart, and reading that took the place of the
  only copy left. The copy is kept in `your versions` now, by `TelemetryFiles`; a host of `DeviceFileTransfers` alone does it in `setBeforeReplace`.
- **Save goes over what another program wrote only when you say so.** With edits in the tab it took the place of the other one's, whatever the line over the file said. `FileViewer.save()` asks; `FileContent.save()` returns a
  reason, and `otherOnDisk` is set, and `saveOver()` is the way on after an answer.
- **Discard is about the files that the question named.** Another one may have edits by the time it is answered, from a second window: it is asked about then. `UnsavedChangesDialog.askAll(files, then)` is the way for a program;
  `OpenFiles.saveAll()` and `discardAll()` stay as they were.
- **The copies of a device without an ID** are under its address, which is no device ([which device it is](doc/QmlElements.md#which-device-it-is)). So the line beside a changed copy says that it may be another's, with the time
  it was read; `factsOf(file).unsure` has the sentence for a window of one's own. A write that is stopped there says "changed there, or another device", and the log no longer calls another description "another firmware" alone.
- **What another program writes into a file the moment it comes is that program's.** It was recorded as what the device had, no `≠` was shown, and the next reading replaced it.
- **In Transfers a file that is opened goes before the downloads that wait**, never before the one that runs. `DeviceFileTransfers`
  says what a row waits for (`waitingFor`) and how often it was begun (`tries`), and gives its host the chance to keep what a file that
  was read to be shown is about to replace (`setBeforeReplace`), and to say that it is not wanted any more (`setMayOpen`). A host that asked about what stands there gives
  `download()` and `openIn()` what it asked about, a `DeviceFileTransfers::Place`, and no file of another size or time is replaced. A read that ends with its connection before the
  first byte is a failure; it said "Cancelled". The ids of its rows are of the whole program now. What stands in `figures` is there
  in parts, for a row without room for all of it: `amount` and `timeLeft`.
- **The words of the files' panels, in every program that has them.** They say "on this computer" where they said "in the project", which only the client has. *Retry*
  is *Try again*. A download that fails says why without "Stopped:" ("the device could not read it"), one that is cancelled "Cancelled, nothing saved", a file that is opened
  "Opened". A program or a check that compares these words has to follow; words on the screen are not part of what is frozen.
- **In Transfers no reason is cut.** One without room beside the name has a line of its own. While a file is read the rate gives way first, then the amount, and the
  time left stays. The folder's picture is always there and not only under the pointer, and the row that runs is brought into sight. A row tried again says how often.
  - `openingsShown: false` leaves out what is read to be shown, which its tab says. `writeAgainRequested(id, overwrite)`: with a handler, *Write anyway*, *Write
    again* and *Try again* of a write are its to do; without one a press writes, as before.
- **The device's list:** a file that cannot be read, or whose copy was changed, says so over its whole row, and in *Properties*. The keys show on its first row the moment
  they come. A folder's menu names Ctrl+S only while no file is chosen, for with files chosen the key takes those. `quiet` and `openable` are for a program of one's own.
- **A file that was read has the keys**, where they stayed on a *Cancel* that nobody saw any more.
- **A file that is shown from before what is on the disk says so**, on its tab and in a line over it, for as long as edits, or some that were taken back, keep it: *Show it as it is now*.
- **Members of a struct that changed places stand in the warning colour** in the table of a refused firmware, with the member and its place before and now: `Order`, "Ki 2nd, Kd 3rd", "Ki 3rd,
  Kd 2nd". C++ that writes such a struct in braces still compiles, and its numbers land in other members. Its `weight` is `"misleads"`; it was `"minor"`.
- **Ctrl+Tab in a tree, a table or the bytes** goes on to the window or the tabs around; it walked out of them as Tab does.
- `FileViewer` can have *Download* and the words for a file that waits, and is told where *Save a copy as…* begins: `downloadOffered`, `waitingFor`, `ofDevice`, `changesOffered`,
  `saveFolder`, `low`.

## 1.10.0, with SDK 1.4.0 (December 2026)

**Update if you have two devices of one kind.** With the same firmware, and one connected after the other in the same window, 1.9.0 and before
took the second for the first:

- A value typed for the first and not applied stood in *Details* of the second as an edit of its own. One press on *Apply* wrote it into the second device. So it
  was with a write that had got no answer, with the arguments of a Command or a Service, and with a text that waited in a row of the Watchlist.
- Polling that the lost connection had stopped began on the second device by itself.

The library knew a device by its description, which two of one kind have in common. Now it asks the device's ID, from its identity file
([Which device it is](doc/QmlElements.md#which-device-it-is)):

- **The same ID**: as before. What was typed is back in its place, and polling goes on.
- **Another ID**: nothing of the first one comes along. What was typed for it is in the Log once, with its name: "control/Setpoint = 2000, typed for Pump 3 and not
  sent; this is Pump 4".
- **No ID**, as with many a board on a bench: it may be the same device and may not. *Details* shows what this one holds, and beside it "Typed before the break:
  2000 · this device does not say which one it is", with *Put it in*. Nothing is written before that and *Apply*. Polling waits for *Start*.
  Give each of your devices an ID of its own, the microcontroller's own number, and all of it goes on by itself. **One ID in every board is worse than none:** they
  are one device to the program then, and it is as it was in 1.9.0.
- Whatever you do then, what was typed is not lost: it is offered again after another break, with the newer text of a value you typed anew. Send something else from there,
  cancel an edit or go to another endpoint, and it is in the Log. *Execute* and *Call* wait until you have put it in or typed a value: a Command does not go with its start values in place
  of yours.

And polling comes back at last when a Field stood in *Details* as the connection was lost: it said that it would and did not.

For a host in C++ with a `DynamicConfiguratorBinding` of its own: `DynamicConfiguratorProvider::setDeviceIdentity()` says which device it is, before each `setBinding()`;
without it the device is one without an ID. `QtConnectionBinding` and `TelemetrySession` do it by themselves. *May still change.* Nothing is to be changed in what compiles
with 1.9.0. It is 1.10 and not 1.9.1 because *Put it in* and `setDeviceIdentity()` are new.

## 1.9.0, with SDK 1.4.0 (December 2026)

Compatible: an application changes nothing.

- **A menu whose row goes while it is open leaves the window its shortcuts.** The Watchlist cleared, the device gone, a curve or a file taken
  away while the menu stood there: after that no shortcut of the window worked, until a menu was opened on the same list again. It was so in the
  Watchlist, Details, the Batch, the Plot's chips and measurements and a table, with the style `TelemetryDark`. And in the Plot no right click opened a chip's menu
  any more, once the chip on which it was last opened from the keyboard had gone.
- **The Watchlist has its turn beside a program that never pauses.** One that writes or reads again from every answer left no gap, and the Watchlist
  waited for one for as long as that went on; a `TelemetryField` that it reads for waited with it. Half an interval after a reading was due, and half a second
  at most, it takes its place behind what is on its way: one reading an interval, and no more. In a gap it goes at once, as before.
  The last free of the queue's eight places it leaves alone: beside a program that keeps seven or all eight it waits for a gap still. In C++, a host that adds a
  condition of its own to the `busy` of a `WatchlistSource` from `watchSource()` adds it to `held` too, or takes `held` away.
- **A Batch of several transfers waits for room.** One that found the connection's room for requests taken by a large write stopped there; it goes on now.
- **The Plot's *+ Value*** offers another Plot also for what this one has no free curve for, where the program has several
  (`TracePlot.newPlotAvailable`) and another one holds it all. It did so past 8 curves only, and a full Plot just refused. An element of an
  array that is on the Plot already is said to be so; the answer was how to write a path, and with the dots of old. The open row stays in
  view when what it plots makes the chips more than their three rows.
- **The empty Plot** says that its values come from the Device tree or the Watchlist; it named the Watchlist alone.
- ***Move smoothly*** is in the Plot's menu only where the graphics card draws. Where the processor does it changed nothing.
  `TraceView.canGlide` says which it is. *May still change.*
- **What a long recording gives is said.** Past 16,384 readings of a value in view the curve has the first, lowest, highest and last of each piece of
  time, and just that was saved and copied: "Saved 5,888 readings" of 20,000. Now it says "Saved the lowest and highest of 20,000 readings to …. Zoom in for
  every reading.", and so do the end of the copied text and the name offered for the file; the file itself is a table as before. Measure took mean
  and deviation from the same few, 3.4 where the mean was 1: they are marked `≈`, with the reason over the table. Zoomed in they are exact.
  `TraceView.measureRange()` has `held`, `heldNumbers` and `recorded` for it, `statistics()` has `thinned`, and a program that gives its own
  long runs says so in `WatchTraces::setRecorded()`. *These may still change.*
- **A download keeps a file that came to its place, or was changed there, meanwhile.** It replaces what stood there when it was asked for, and no longer
  whatever is there when its last byte has been read, which may be minutes later behind others or on a slow line. The row then ends as failed and says
  so; its *Retry* replaces what is there by then. The same for a file read to be shown (`openIn`): a copy saved meanwhile stays.
- **A cancelled download has *Retry*** in its row, as one that failed.
- **The runs of a recording that is being written** go on in the list (`RecordedTraces`, `TelemetryHistory`) also where the file takes more than three
  seconds to read, on a slow disk or over a network. The list was asked for again every three seconds, and each answer thrown away for the next.
- **A run stays whole when the connection was lost and came back.** `TelemetryHistoryPlot` showed what was recorded since the break and nothing from
  before it, with the zoom back at *All*; or it stood still with *Follow* on. The file had everything all the while. It now draws the run from its first
  reading to its newest, and each break is a pause. `runs` has one entry for a run, where each connection was an entry of its own, so `runIndex`
  and `selectRun()` count runs; `sessions` of an entry says how many connections there were. One connection of a run can no longer be chosen by itself, the
  `key` of an entry is the run's, and of an earlier run laid over (`addFromRun`) it is the last connection that is drawn. Another choice of `paths` in the recorder is
  the same run going on too. `TelemetryHistoryTraces` does the same; `RecordedTraces`, which the Telemetry Client draws with, is as it was.
- **A day out of a week-long recording is a line, not a row of dots.** Past 16,384 readings in view the curve has a few of each piece of time, and
  the Plot took the time between two of those for a pause. It now knows how long a piece is; where nothing was read for longer the line still
  breaks. A program that gives its own long runs says it in `WatchTraces::Thinned::pieceNs`. *May still change.*
- **A long recording that is followed is read whole now and then, not at every look.** Once 16,384 readings had come after a value was read, each look,
  twice a second, asked for all of it anew and put an end to the read before. Where that takes longer than half a second it was never done, and the
  reader worked without a pause: 46 s of processor in a minute for an hour at 1 kHz. Now one read ends before the next is asked for, and a longer
  run waits for more, up to 65,536 readings.
- **What is not there of a state is said too.** One that changes at every reading is kept up to 65,536 changes and what came after was missing without
  a word: `measureRange()` has `held` for it, and so have the saved and the copied text. The number of a state's readings was one too high when one came
  while it was read.
- **The table a Plot saves is marked as UTF-8**, as the Modbus map's is: without it a spreadsheet may take "°C" for something else. A program that reads such a file takes the
  three bytes before the first heading away, in Python with `encoding="utf-8-sig"`.
- **A recording of several days says its days.** In `runs` it is "16 Dec 08:00 to 23 Dec 08:00 · 7 days", no longer "16 Dec 08:00–08:00 · 168 h 00 min"; the
  axis goes on from 12 hours to steps of days, weeks and a year, where the labels of a week stood on each other; the cursor and Measure say the day,
  and a time over an hour with its hours; so does the caption of a pause of a day and more.
- **What is wrong with a file is said plainly.** A `TelemetryHistoryPlot` whose `file` is not there says so, where it was "Nothing is recorded yet."; and
  one that is no recording is "this file is not a recording". A run whose device is away is no longer called "ended unexpectedly" while the
  program goes on with it.
- **A tab with a table closed right after it opened** left "attempted to evaluate a function in an invalid context" in the program's output.

## 1.8.0, with SDK 1.4.0 (December 2026)

Compatible: an application changes nothing. All that is new *may still change*.

- **A new project has your device's own values in its window**, each with what fits it. `tools/create_project.py --target qt-device` takes the device's
  description and the names of the values: [from your own device, at once](doc/YourDeviceIn15Minutes.md#from-your-own-device-at-once),
  [all options](doc/ProjectStarter.md#made-for-your-own-device).
- **`--plan` says beforehand** what would be made and everything that is missing, and writes nothing. A `qt-device` project is whole or not
  there: when the disk fails, nothing of it is left. An empty folder is taken. `--libraries` stands for the three prefixes.
- **`--here`** writes `CMakeUserPresets.json` for a program that came from git.
- **For a program that reads the answers of `--json`:** `folder-there`, `bad-name`, `name-taken`, `library-older` and `folder-letters` have more facts, and a
  refusal has all of what is in the way in `problems`. There are [eight new states](doc/ProjectStarter.md#for-a-program-that-calls-it).
- **`TelemetryConnectionBar.network`**: `false` for a device that has only a serial port.
- **[`TelemetryChangesTable`](doc/QmlElements.md#telemetrychangestable)**: the refusal's table of what changed, for a window of your own over any
  two descriptions.
- **The device's `descriptor.bin` leads to a program of one's own** in a host that makes them: `programRequested` of `DeviceFilesPanel`
  and `FileViewer`. In a program that does not listen, menu and view are as they were.
- **Three states of the style that could not be seen:** the frame of an accented button that has the keys, which had the colour of the button, a check
  box that cannot be ticked, and the last letters of a tab's name before its count.
- **`TelemetryConnectionBar` begins where the program says, once that has changed.** What a person chose last won over it for good: a port
  changed in the code changed nothing, and a new program with the name of an old one looked for the old one's device.
- **`DeviceFileTransfers.allowChanges`, on by default, is a program's lock for the files.** A copy that waited its turn was written also after the
  program was turned back to read-only, and *Write anyway*, *Write again* and *Try again* began one at one press. Off, no write begins: one that waits, that
  still compares or is asked for ends as "Not written: changes to the device were locked", and the panels' buttons are grey. One whose bytes are on their
  way goes on to its end. A program with a lock sets it wherever the lock changes: `transfers.setAllowChanges(provider.allowMutations())`.
- **A CSV table could stop the whole window for good.** At certain sizes a scroll bar hid the widest row, the column became narrower without it, the bar
  went, and so on without an end. A column now stays as wide as its widest cell seen so far.
- **One archive has all the sources**, `telemetry-ux-1.8.0.zip` on the page of the releases: UX, the SDK and what the serial port is built from.
  `Install.bat` or `install.sh` in it says what is missing, asks where to and builds the libraries once; an older installation stays whole until
  the new one is. Libraries that an earlier `tools/install_packages.py` made it does not replace, for they have no list of their files: rename their
  folder first, or choose another. [Install the libraries, once](doc/YourDeviceIn15Minutes.md#the-archive). The page has them in `C:/Telemetry`, where it said
  `installed` and `C:/libraries`. The way with git is there as before.

## 1.7.0, with SDK 1.4.0 (December 2026)

Compatible: an application changes nothing. All that is new *may still change*.

- **A session keeps a log**, `TelemetrySession.log`: the connection, every write and every call of its elements and panels, with the
  reason where one was not done, and what is wrong now. Lines of your own go into it with `add()`, `warning()` and `error()`, and
  `TelemetryProblem` says what is wrong as long as a condition holds.
  [The log, and what is wrong now](doc/QmlElements.md#the-log-and-what-is-wrong-now).
- **A run of the Batch is in it too**, as one line: "5 of 6 done · 1 refused", with each item under it. It left no trace before. A program
  with a log of another kind hears it from `DynamicConfiguratorProvider::batchOutcome()`, in the form of `operationOutcome()`.
- **"Refused" is what the device did not do.** A Command or a Service that ran and answered `Failed` is "failed on the device" in every
  line of a log. Where the device answers that it had too little room, or an internal error, it may have run all the same: a line then says "not
  confirmed · …, and it may have run", as a warning, and the `outcome` of a `TelemetryCommand` and a `TelemetryService`, the
  `writeOutcome` of a `TelemetryField` and the panels say `Unknown`, where they said `Refused`. What waited its whole
  time for the connection says that, and not that the device did not answer.
- **`TelemetryLogPanel`, `TelemetryProblemsPanel` and `TelemetryProblemsButton`** show it. They came from the Telemetry client.
- **For a program that uses the models by itself**, `LogModel`, `LogFilterModel` and `ProblemsModel`:
  - `text()` and `saveTo()` write the day before the time, `2026-12-26 14:02:07`: a line in a file has to say it.
  - `text([])` and `saveTo(file, [])` are nothing. They were the whole log, so a filter that found nothing saved everything.
    `text()` without an argument is the whole log. `ProblemsModel.text([])` is all problems, as it was.
  - The filter takes what is typed as words, each looked for by itself: `refused 28` finds "= 28 refused". It was one phrase.
    It looks through the whole list of an event, not the first 20 lines of it, and for `13:12` in the time.
  - `added(line)` tells every event once, an operation when it has ended. `appended()` never told how one ended that took longer than
    a second.
  - `clear()` can be undone, `post()` takes events from any thread, `record()` gives the line's number.
  - The connection's problem keeps its reason while the connection is made again; "Connection dropped." stood there meanwhile.
  - Two providers of one session wrote over each other's lines in one log: the keys of `operationOutcome()` are of the whole program now.
- **The headers `Telemetry/UX/EventLog.hpp` and `SessionProblems.hpp` are where they were**, and come with `TelemetryUX::core` and
  `TelemetryUX::reading` now, so a program without a window has them.
- The window of [your device in 15 minutes](doc/YourDeviceIn15Minutes.md) has the log at its bottom. A project made before gets it with one line:
  `TelemetryLogPanel { log: Device.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }`.

## 1.6.0, with SDK 1.4.0 (December 2026)

Compatible: an application changes nothing, but for a project that has a file `device/descriptor.bin` already, as the page of 1.5.0 let you
fetch one: it becomes a program for only that firmware at the next build, and needs Python 3.10 to configure. Move the file to another
place, and the program works with any firmware as before. 1.6.0 needs SDK 1.4.0, which makes the types.

- **A program for only one firmware of its device.** Put the device's description into the project as `device/descriptor.bin` and build:
  no other file changes, and `telemetry_program()` does the rest. The program then refuses a device that describes itself otherwise, before a value is
  read or written, where one for any firmware would take 25 K for 25 °C. In C++ the device is a class of its own, and the build warns of a name
  in QML that the device does not have. [Who wants it, and how](doc/YourDeviceIn15Minutes.md#any-firmware-or-only-one). *May still change.*
- **The refusal stands in the window**: what changed, what each change asks of you, and *Save the new description*, which replaces that one file
  of the project; build again, and the program works with the new firmware. `TelemetryConnectionBar` shows it, and **`TelemetryRefusal`**
  in a program without the bar. *May still change.*
- **`TelemetrySession`** has `types`, `refused`, `otherDevice`, `changes`, `device`, `descriptionFile`, `savable`, `saved` and `saveDescription()`.
  `reconnectInterval` does not try a refused device again, nor a program's own mistake in `types`. *May still change.*
- **The training device has a next firmware** to try it with: `training-device 5577 next`.
- **A slider writes when it is let go**, in the new project and on the pages, not on the way: a motor that is pulled from 500 to 1000 does not jump to
  3000 in between. In a project made before, take the slider and the number beside it from
  [the new `Main.qml`](examples/qt_device/Main.qml).
- **[Your device in 15 minutes](doc/YourDeviceIn15Minutes.md#join-it-to-a-project-of-your-own) no longer sets `CMAKE_PREFIX_PATH` for the whole computer**
  (`setx`, `~/.profile`): that took the place of whatever stood there for other libraries. The folders stand in the project's `CMakeLists.txt`,
  or in `CMakeUserPresets.json`. If you ran `setx CMAKE_PREFIX_PATH`, look at that variable in Windows' *Edit environment variables for your
  account*: take it away, or put back what was there.
- **The lines that join the libraries to a program you have** are files now, [`examples/into_your_program`](examples/into_your_program/README.md), and each of the
  programs finds its device again when it was gone.

## 1.5.0, with SDK 1.3.0 (December 2026)

Compatible: an application changes nothing. It is released with SDK 1.3.0, whose calls by name the new project uses.

- **A program of your own for one device, from nothing.** `tools/create_project.py --target qt-device` makes it: nine short files, a
  window that connects over the network or a serial port, shows a value, changes one, draws both, with a class in C++ and a script. It was
  a pair of programs before, a device and a window; the device is now [an example of its own](examples/training_device/README.md), which
  `tools/install_packages.py` builds as `installed/training-device`. A project made before works as it did.
  [Your device in 15 minutes](doc/YourDeviceIn15Minutes.md) is written anew around it, and shows how to join the libraries to a project
  you have. With `--json` the creator [answers to a program](doc/ProjectStarter.md#a-program-of-your-own-for-your-device).
- **`TelemetryConnectionBar`**, the top of such a window: the address or the serial port, the button, the state and why there is
  no device. It fits from 280 pixels on, remembers the last choice, and its reason does not blink while the session tries again.
  *May still change.*
- **`TelemetrySession.missing`**: the paths that elements of the session name and the connected device does not have. **`trying`**:
  there is no device, and the session is looking for it. *May still change.*
- **`TelemetrySession.problem` stays said while `reconnectInterval` tries again**, until there is a device or another reason. It was
  empty during each attempt. A program that called `open()` itself sees no difference. And a device that gives its files but no usable description says so
  there; `problem` was empty.
- **`<Telemetry/Program.hpp>`**: `useTelemetryStyle()` and `showWindow()`, which shows the window or, in a window and in the log, the
  file and the line that are wrong. **`telemetry_program()`** in CMake tells Qt of the file that holds the connection, and says what is
  forgotten. *May still change.*
- **`SerialLink.portDescriptions`** says what each port is. *May still change.*
- **A combo box of the style is as wide as its words.** One that says no width of its own cut them: "Netw", "1152".
- **`FileViewer` no longer shows *Write to the device* on its own row**, where nobody could hear it. A `FileEditTools` of the host's has
  it as before; `writeOffered: false` takes it away there. *May still change.*
- **Every panel is readable in a plain window**, as Qt Creator's wizard makes one. In an `ApplicationWindow` or a `Window` on a light
  desktop the Plot had black letters on its dark ground (*Follow*, *10 s*, *Measure*), and the panels for the device's files were light
  with light letters: they took the window's colours, not the Theme's.
- **`add_subdirectory()` of this repository needs nothing more of Qt named in your project.** CMake warned that `QuickControls2` "is
  mentioned as a dependency, but not declared" where the project had asked for `Quick` alone.

## 1.4.0, with SDK 1.1.0 (December 2026)

Compatible: an application changes nothing.

- **New things may still change for a while**, and say so: [What may still change](#what-may-still-change). `1.4.0` is the
  first version that has such.
- **The device's defaults are on the screen, and one press puts them back.** Under a table whose values declare
  defaults, in Details and in the Batch's pane, there is a line: a button, "Reset 3 values to their defaults" or "Reset to
  default (500 ms)", and beside it what they become: "Kp 2.5, Ki 0.4, mode Auto". It fills the draft; nothing is
  written before Apply. Undo stands beside it until the next change, for a Command and a Service too, which have no
  Cancel. A grey button says why: "All 4 defaults are in place", "Changes are off". Until now only a right click led there.
- **A backend of your own** that answers `EndpointDetails::defaultsUnder()` has the line by itself, with its count. For
  the names, the reasons and Undo it adds three keys to that answer, `known`, `away` and `replaced`, and overrides
  `takeBackDefaults()`. These may still change.
- **Corrected with it:**
  - Before the first read `defaultsUnder()` said that every value differs, and the row's menu offered a reset that did
    nothing. It says 0 now, and `known: false`.
  - "Not changed: “999”" stayed under a value that had got its default since.
  - One reset of many values told its panels once for each; now once.
  - The Watchlist's "Add 3 defaults to the Batch" ended in a refusal for values inside a struct, which is
    written whole. The item is grey there and says so. `WatchLimits::defaultsRefusal()` gives the sentence; it may still change.
  - The Watchlist's "Add 2 saved values to the Batch" of a parameter set had the same fault, for a selection and in the `⋯`
    menu, and has the same cure: grey, with the reason. `WatchSets::savedRefusal()` gives the sentence; it may still change.
  - Ctrl+Z over a draft said "Undo does not take back a write", though nothing was written: "Nothing is written yet.
    Cancel puts back the values read."
- **Each of several Plots draws what is dropped on it.** A program with more Plots than one, `plot.traces.newPlot()`, writes
  `TracePlot { provider: device; traces: itsCurves }`. A value from the Device tree is then drawn on the Plot it falls on, and
  that Plot has its own "+ Value": all or nothing against its own free curves, one step of Undo, the Watchlist left
  alone, and what the Watchlist does not read is read for it. Until now both drew on the first Plot, whatever `traces` said, so a
  host had to leave `provider` out. `PlotFeed::forPlot(traces)` and `TreeDrops::forPlot(traces)` are the same for a program;
  they may still change. A backend of your own overrides them if it has several Plots; without that nothing is offered
  on another Plot than its first, where the first took it before. For that the panel has to know the first one's traces: over
  such a backend a host gives `plot` or `provider` too, and not `traces` and `drops` alone. With those two alone a drop goes to
  the backend's one Plot, as it always did.
- **A second Plot keeps its curves.** A host that made them in a binding, `readonly property var curves:
  device.plot.traces.newPlot(dock)`, got new ones, empty, when the device connected, when it went and with every read in
  Details, for `PlotFeed.traces` announced each of them as a change of its own. It is one object for its life, as its
  comment always said, and announces nothing now.
- **"+ Value" speaks of new Plots only where there are any.** Past 8 curves it said that several Plots "come later" and that "this
  window has one", also in a window of five. A host that can open one more says so, `TracePlot.newPlotAvailable`, and
  opens it on `newPlot(lines)`: the link is there, and Ctrl+Enter does the same. Without that nothing is said, and
  Ctrl+Enter is Enter. Both may still change.
- **A Plot that has the Watchlist and no provider** (`TracePlot { traces: …; watch: … }`) looks before it takes a drop: what
  does not fit is refused on the frame, before the release, and the Watchlist stays as it was. It used to promise the drop,
  add everything to the Watchlist and then draw nothing.
- **A recording goes on in the same run when the device comes back**, as it always said it does. Now and then a cable pulled
  for a second split it in two: a `TelemetryRecorder` that had something else to do in the moment the connection ended, as it
  has each time the file has taken a reading, took the device that was going for another one without a name. The run
  ended there with the reason *another device*, and the rest was in a second one. The runs a file was split into
  are both whole; they stay two, and every run on one axis shows them one after the other. Two rarer ways to the same are
  gone too: a connection that ended before the device had said who it is, and a new name of the device that could not be read
  back. A run ends for another device, another description, another file, and when it is stopped.
- **No run is begun of a device that has gone already.** A connection that ended before the device had said who it is could
  leave a run without readings, of an unknown device.
- **The first reading is in the file.** What was read while the file was being opened was lost: with a value a minute
  (`interval: 60000`) a new run was empty for its first minute. It is kept until the file is open, 1,024 reads at most, and a run
  begins when its values were asked for, not when the file was. Only a connection that ends, or `paths` that change, in
  that same moment still take it along.
- **UX can be built without Qt Canvas Painter**, a module of Qt under the GPL, version 3, or a bought licence, which every program
  over the panels carries: `-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF`, or `--without-canvas-painter` of
  `tools/install_packages.py`. On by default, as it was. Without it nothing of the module (nor Qt Widgets, which came with
  it) is in the package, in a program or in the folder it is given away in, and the processor draws the curves of the
  plots. What that means for a program given to others, and for the plot:
  [Your device in 15 minutes](doc/YourDeviceIn15Minutes.md#given-to-others).
- **Where the processor draws the plots, it draws lines several times quicker**: in a UX built so, and everywhere without a
  graphics card (Qt's software scene graph, on some remote desktops and virtual machines). With a reading every 100 ms,
  eight lively curves took 83 ms a frame and take 24; the picture is the same to the bit.
- **Corrected:** on a plot of one's own over `TelemetryHistoryTraces`, a declared value that was taken off came back by itself
  when a change of the run left the plot empty: all of them taken off, or the one that was left not in that run. It stays off.
- **An array of the device can be looked at as a picture.** `TelemetryArrayPanel { session: dev }` shows one at a time: samples as
  a line, a spectrum as bars, live or held still. The person chooses the array and types what one step of it is, `0.1 ms`
  or `50 Hz`; the axis, the cursor and what is copied then speak in it.
  [What it is and what it gives a program to keep](doc/QmlElements.md#telemetryarraypanel).
- **Show as a picture** in the row menu of the Device tree, Details and the Watchlist, for a program that listens to their
  `arrayPictureRequested(path)`. In a program that does not, the menus are as they were.
- New beside them: `TelemetrySession.arrayPaths`, `TelemetryArray.active`, `readAt` and `textAt()`, `TelemetryArrayStep`.
- **Arrays leave the line to the rest.** One array of a session is on its way at a time, whichever of them a program reads, and
  after it none is asked for until as long as it took has passed. On TCP nobody notices; over a serial line a `TelemetryArray`
  asked for faster than the line carries it comes at half the line's rate, and the Watchlist and the Fields have the other half.
- **`TelemetryArrayPlot` writes a unit that takes no prefix as it is**: `rpm` was `krpm` from 1,000 on, and `ms` as a step's unit
  became `kms`. Its cursor says a place too small for the axis' unit in its own: `50 Hz` on an axis in kHz, where it said `0.05 kHz`.
- `TelemetryArray` says of a matrix which of its rows can be read, and of a request the connection had no room for nothing: it
  asks again. It said "the connection was busy" and its picture turned grey for a moment.

## 1.3.1, with SDK 1.1.0 (December 2026)

Corrections: an application changes nothing.

- **A value can be dragged from the Watchlist onto the Plot again**, one row or the selection, from the List and from the
  Tree. The panel took every press on it for itself, and a row's drag could not begin.
- **Units stay in the Watchlist's tree.** They were gone from beside the values after a change from List to Tree or
  back, though the device declares them.
- **The history follows the recording that runs, also when the file holds earlier ones.** From a program's second start on, a
  `TelemetryHistoryPlot` made before the recording began stayed on the run of the start before. A run chosen by hand
  (`selectRun`, `selectAllRuns`) stays chosen, as before. The values it names are drawn of each run that has them, also when
  the run shown before had not all of them. On a plot of one's own over `TelemetryHistoryTraces`, one that was taken off
  stays off, as before.
- **A state keeps its name with every run shown.** The Trend called the states of an enum *Code 1* there, on the lane
  and on the chip, where one run by itself had *Run*. When two runs name a state differently, the newest run's name stands.
- **Late first readings of several sessions come together.** With values of two or more other sessions laid over the one
  shown (`addFromRun`), and the first reading of each recorded after it was laid there, one `refresh()` brought one of
  them. It brings them all; they are read one after the other, and a session whose list the user asks for goes first.
- **A file another program writes grows on the Trend when it is asked for.** `RecordedTraces::refresh()`, and `open()` of the
  same file, listed the new runs and times, but added nothing to a value that had readings: only the run named by
  `liveRunId` did. Now they add what the plotted values gained since the last look. Nothing is looked for by itself: a
  host that shows such a file calls `refresh()` when it wants to see it grow, and again once `busy` is over, and gets
  `refreshing()` and `refreshed()` when there was something new. A run this program writes is followed twice a second as before.
- **"+ Value" on a Plot without a device is off**, and not only pale: a program that measures the contrast of its texts
  passes over it as over any control that is off.
- **`DescriptorView.qml` can be read by Qt Creator.** Its editor said "Expected token `identifier'" at a variable called
  `short` and understood nothing after it. The program was never affected.

## 1.3.0, with SDK 1.1.0 (December 2026)

Compatible: an application changes nothing, and a recording made by 1.2.0 opens as it did. The file's
format is the same version 7.

- **A pause of the disk no longer ends a recording.** What waits for it is bounded by memory,
  `RecordingLimits::queuedBytes`, 32 MiB instead of 4, and not by 128 requests any more: `queuedItems` is 0 by
  default, which means the bytes alone. A host that sets it has the count beside the bytes, as before. How long a pause
  that rides out is measured in
  [the library's README](lib/recording/README.md#what-one-recording-takes-and-how-long-a-pause-of-the-disk-it-rides-out).
- **The writer is faster than a long list is read**, so the queue empties again after the pause. Up to 1,024
  requests that wait go into one transaction (it was 64), so that many may be named as not saved when one fails. The
  `-wal` file beside a recording being written grew to 46 to 55 MB at full speed (a checkpoint comes every 32 MB, it was
  4), and the writer keeps 16 MiB of the file's pages in memory.
- **A run keeps what its last 4 sessions declared**, not every one: with 8,192 values each took some 2 MB of the
  process for as long as the run went on. `submit()` refuses a frame of an older session; a program that begins a
  session when its list changes never has one.
- **A file another program holds locked is waited for 30 s**, not 1 s: `RecordingLimits::lockedMs`. That is SQLite's
  own lock; a program that locks bytes of the files for itself still ends the recording at once. So is it at the
  end of a recording, whose `progress().state` stays `Draining` until then: a program that waits for the end before it
  closes should say so. `progress().lockedMs` is new: how long the file has been waited for, 0 when it is not. Opening
  the file waits 1 s as before.
- **One session takes 8,192 values**, a full Watchlist, with 2 KiB of description for each; it was 4,096 values and
  1 MiB for all of them together. The catalogue of `HistoryReader` and the Trend take as many. `recordableValues(session)`
  says how many of a list's values fit, so a host need not try them.
- **Every run of a recording is offered, whatever its size.** `HistoryResult::runs` of a `Catalog` lists the runs and
  sessions, 4,096 at most, apart from their values; `sessionsListed` says how many of them, from the first, have all of
  theirs in `seriesList`. `HistoryRequest::Mode::Values` reads the values of one session, and a `Catalog` with `paths`
  finds these values in every run. `RecordedTraces`, and `TelemetryHistory` with it, took the runs out of the newest
  4,096 series before: a recording with more offered its newest runs only. The values of a run beyond the first 8,192
  series are read when it is chosen: `values` is empty and `loading` true until they are here, and `valuesOf()` is empty
  until `runsChanged`. `catalogLimited` is true only when something is left out for good: the oldest of more than 4,096 runs
  and sessions are neither listed nor drawn with every run.
- **The Trend says that there are no readings only when there are none.** It said so for up to a quarter of a second when
  a run was chosen, and for good when a run ended while its values were being listed; the last reading of a run that
  ended at the wrong moment was missing from its curve. `RecordedTraces::loading` is true as well while none of the
  plotted values has a reading and something is still read, or the run still written. `TracePlot` shows its
  `waitingText` a frame or two after the values are plotted, and not at all when they are read by then.
- **The Trend says why a recording can't be read, and reads again what failed.** With its file gone, damaged or held by
  another program `loading` stayed true for good, and `TelemetryHistoryPlot` said *Reading the recording…* or *Nothing is
  recorded yet*. Now `loading` ends with a `problem`, which stands where the graph would be. `refresh()`, `open()` of the same
  file and `selectRun()` of the run shown read again what failed; the readings of a value were not, however often the
  runs were. A host with words of its own (`waitingText`, `emptyText`) puts `problem` before them.
- **A reading that comes late is on the Trend.** In a recording with more than 8,192 values in its sessions, a value whose
  first reading came after its session had been looked at, and after newer sessions had taken its place in the first
  read of the file, was called without readings until the file was opened again. Its session is read again now.
- `DynamicConfiguratorProvider` has `watchlistActive()` and `watchlistPending()`: the Watchlist's own rows alone.
  `watchActive()` and `watchPending()` are true for the values the Plot reads itself as well, so who keeps the
  Watchlist's readings could not see them end.
- The reader of 1.2.0 lists 4,096 series of a recording whose session has more; the values are all in the file.

## 1.2.0, with SDK 1.1.0 (December 2026)

Compatible additions: an application changes nothing. A program that reads the panels by their object names,
as a test does, finds the changes under *What a test may see*. Before you build a device with SDK 1.1.0, read
the two notes its [release notes](https://github.com/shpegun60/telemetry-sdk/blob/v1.1.0/doc/ReleaseNotes.md)
begin with.

- **Details and the Batch's item pane use the room they have (DE-3).** The table of an endpoint without arrays
  runs over the whole pane instead of stopping at 34 em: Name ends at 14 em or at its longest name, Value and
  Range are as wide as their types need, whatever is read, and the last column takes the rest. From 52 em (about 700 px) the endpoint's facts
  stand in a column at the right edge, one a line: *Kind*, *Size*, *ID*, *Modbus*, and a Command's or a
  Service's type names; where the longest name, value, range and type do not fit beside them they stay lines
  above the table. What the table shows itself, the type, the members and the range, is no longer said twice.
  An array's table is as it was.
- **A button stays where it is.** Read, Execute and Call stand at the pane's right edge in every state. Cancel
  and Apply, or the notice that changes are off with *Allow changes*, appear on their left, and Read turns grey
  while an edit is open instead of giving its place to Apply. While a write is under way the three stay, grey, and
  it is Apply that says *Applying…*. The status has a line of its own under the title,
  a second line at most and the rest in its tooltip. A button that goes or turns grey while it has the focus
  gives it to the table's current row, so a second Enter never presses its neighbour.
- **The accent that marks a new time lies on that time.** It stood up to 19 pixels beside it in *Applied*,
  *Executed* and *Called*.
- **What was shown stays when the link ends (DE-5).** Details emptied itself and said *Select a Field…*, and a
  Batch item lost its values and facts. Now the endpoint stays with its facts and its values as last read, muted
  and with the time of that read, under *Connection dropped 21:07:12*. When the same device is back (the same
  descriptor fingerprint) the endpoint is selected again and read once; another device starts empty. That read is
  as any other: until it is answered the provider is `busy` and `selectEndpoint()` returns false.
- **An edit not applied is not lost with the link.** It waits, and is applied or cancelled by the operator.
  A write, a Command or a Service that was sent and not answered says so in words, *Unknown: sent 21:07:12, no
  answer. Read to see what the device holds*, and is never sent again by itself. While there is no connection
  Read is grey, and the line ends with *Connection dropped* instead of sending the operator to it. *Not applied ·
  device holds N* is said only after a read that followed; until then *last read N*.
- **Cancel says what it does after a write that was sent**: *Clears the typed value. The write was already sent
  and cannot be undone*. Its tooltip promised that nothing is written, which is true of an edit never applied.
- **Apply, Execute and Call are grey while an open editor holds a number that cannot be sent**, and nothing of it
  is in the draft. Each digit goes to the draft as it is typed, 6, 60, 600 and 6000 of a refused 60000, and only
  leaving the cell took them back, so a Batch started before that could send 6000; now the refusal itself does.
  While a Batch runs a row takes no text and no value back: what is typed on into the run is judged when it is over,
  and until then the row shows the digits from before the run. That holds for a cell scrolled away, folded or left too.
  `canApply()`, `canExecute()` and `canCallService()` speak of the draft and stay true meanwhile, so a host's own
  button sends the value from before the edit.
- **A number refused in an array leaves nothing of itself.** With 300 typed into a u8 a click on another cell, or
  the array folded, kept 30, and Apply would have written it. Now the value from before the edit stands again,
  whichever way the cell is left, in a Batch item too when another item is picked; while a Batch runs, when it is over.
- **Tab in an open cell while a Batch runs no longer ends the program.** No cell takes text then, and the search for
  the next one scrolled a long table past, deleting the row the key was pressed in.
- **Why it was refused can be read, and stays**: one line under the cells at the table's width, and after the cell
  is left *[3] not changed: “300” · u8 takes 0 to 255.* until a cell there is opened again or another endpoint is
  picked. It lay over the numbers beside it and went with the cell.
- **F2 after Tab opens the value Tab went to**, not the one it came from.
- **A button says only what its own endpoint does.** While a Batch ran they said *Reading…*, *Applying…*,
  *Executing…* or *Calling…*; now they are grey and keep their words.
- **A Batch write marks what the operator changed** from the value it started from before its first run too, as
  an edited Field's row is marked.
- **What is said under a value follows an edit.** *Below the device's range* stayed under a value that had been
  brought into its range.
- **A column's width no longer passes from one endpoint to the next** where the user has set none: a table
  used to open as wide as the widest value of the endpoint before it.

For a host with a backend of its own; each is optional and has a default:

- `EndpointDetails` has `retained` (false) and the signal `closing()`; `BatchItemDetails` says it for an item of
  an earlier connection. `DynamicConfiguratorProvider` has `detailsRetained()`, `modbusFacts(path)` and the
  signal `detailsClosing()`.
- `status` may carry `working`: false while `busy` is something else than the selection's own action. Without it
  the buttons take every `busy` for their own.
- `selectionInfo` may carry `kindText`, `detailBrief`, `widestNames`, `widestValue`, `widestUnit` and
  `widestType`, and a Batch item's `switchable`. `compactForm` is now true for every endpoint with no array
  inside, nested structures and long enums too. A backend that gives no `widest*` text has the facts above the
  table at every width, and Read, Apply and the status in their new places.
- `ModbusMap` has `facts(path)`, the line in parts (none: the panel shows `line(path)`); `ModbusMapFile` gives it.
- `EndpointPanel` has `infoItem` and `retained`; `ValueCell` has `endAligned` and `typing`, and with `captionRoom`
  -1 leaves its second line to its owner; `ValueModel` has `setWaiting()`; `BatchRow` has `info`, `schema`,
  `answer` and `start`.

What a test may see: `setScalarText()` is called with the value from before the edit as soon as it has refused a
text, no longer when the cell is left, and again when `busy` ends if it took none before; `refreshButton` stays
visible and is disabled while `editing`;
`endpointStatusLine` is under the title and never beside a button; `endpointFacts` is new and
`endpointSelectionInfo` is there only while the facts are above; `gridCaption` is the line under an array's cells,
and a cell there shows no `valueCaption` of its own. In the texts of `writeOutcome`,
`commandOutcome` and `serviceOutcome` the protocol's *OutcomeUnknown* is *No answer: …*, and *previous session* is
*before the connection dropped*.

## 1.1.1, with SDK 1.0.2 (December 2026)

Corrections: an application changes nothing.

- **A float reads as it was meant.** Details, the Batch's item pane and the editors showed an `f32` with all
  its nine digits, `0.200000003`; every window now writes the shortest decimal that reads back to the same
  number, `0.2`, and all of them write it alike: `100000` where the Watchlist, a Batch row, the Viewer and a
  `TelemetryField`'s `text` had `1e+05`. The roles `value`, `editorText` and `canonicalText` of a value model
  carry the same text. *Encoded:* stands under a typed number only when the type holds another one
  (`0.123456789` in an `f32`), and *Reset to default* is not offered for a value that is its default. The
  Watchlist's *Dec* keeps every digit; a recording, an exported table and the Modbus map are written as before.
- **The Batch's "+" row takes what Ctrl+C copies.** An enum by its name, its code or the two together,
  `mode=Idle (0)`, and a code with no name as it is copied, `mode=7 (no name)`; a name with another's code is
  refused (*mode: Run is 1, not 2.*). Names of codes past 2^63 are taken too.
- **A reply's enum keeps its type's name** in the Batch's item pane, `Mode` before the call and after it,
  where it turned into `enum (u8)`.
- **The Modbus map says what a `#` part is.** Over the path of a Command's or a Service's row, such as
  `control/Reset#status.code`, the Viewer's map says whose part it is and what is written or read there, in the
  words of the column *Note*. Three of those words say more than before, on the screen and in an exported map:
  the request and a new call number go in one FC 16, *neither alone*; the number is *the last call served, the
  one the status belongs to*; and the code is *how the last call ended: 0 none, 1 done, …*
- **The Modbus map's row menu is as tall as its items.** The items of *Copy address* stood in the main menu's
  list until that submenu was opened: an empty strip at the end, then *Hex* over the first item. They are made
  in their own menu now. Any `TablePane` whose `menuEntries` gives `items` had it.
- **The row of a single value keeps its Field's name** before a read and after a change of the device's data too,
  in Details and in the Batch's item pane: under *Name* stood only the mark of its kind, and a screen reader heard
  *, Field*. It is the end of the Field's path, or the label a presentation file gives it.
- **A file is written in pieces the device takes.** `DeviceFileTransfers::upload` sent pieces of 1024 bytes to
  every device, and a `DeviceServer` takes requests of 512 unless told otherwise: the first piece of a longer file
  closed the connection. A piece now follows the request the device announces in `/telemetry/batch.bin`, 496 bytes
  for a buffer of 512 and 112 for one of 128; it stays 1024 at most, and for a device that announces nothing. A
  firmware says its real buffers when it is built with SDK 1.0.2; one built with an older SDK says the protocol's
  largest whatever they are, and is still sent 1024.

## 1.1.0, with SDK 1.0.1 (December 2026)

Compatible additions: an application changes nothing.

- **Units stand where a value is typed.** In Details and in the Batch's item pane the unit stands beside
  the value and beside the dash of a value not read or returned yet (a screen reader hears *not read, unit
  V*), so a reading changes the dash only. A held text has no unit, as before.
- **`Copy value` in Details.** A value row's menu, in Details and in the Batch's item pane, copies the bare
  value without its unit: the shortest decimal that reads back to the same number, an enum or a boolean as
  its editor takes it. A grid row copies its current cell. Not offered on a dash or a branch.
- **A Range column stands in Details and in the Batch's item pane**, right after Value, for an endpoint any
  value of which declares a range: `0 to 300`, an end that is the type's own left out (`≥ 5`, `≤ 300`), both
  the type's own: an empty cell and, if that is all, no column. Type gives way first, Range second; what is
  hidden is in the row's tooltip; the header's menu hides, shows and moves it, each pane for itself. Stored
  column layouts without it load as they are. An open array says its range on a line under its name. The
  value model has the role `rangeText` (the last of `ValueModel::Role`), `selectionInfo` may carry
  `widestRange`, and `ValueLimitsWords.hpp` has `rangeShort`.
- **The Batch's rows say units.** `BatchRow::line` and the role `line` of the Batch's list now read
  `value=2.5 V  factor=1.2 V/V`, two spaces between values. `BatchItemDetails::line()`, the list's Ctrl+C,
  parameter sets and the Log keep the bare `value=2.5 factor=1.2`, which the "+" row takes.
- **A decoded view can ask the host for an endpoint.** `FileViewer` has `endpointsShown` and the signal
  `endpointRequested(path, place)` with the places `"details"`, `"tree"`, `"watchlist"` and `"plot"`. For the
  first two the path is the endpoint's, without member or `#call`; for the last two it is the row's own value
  path, member or element included, and only a Field's rows send them. It passes `endpointsShown` and
  `endpointsAway` (why the device cannot be asked) to a codec's view that declares them, and takes its
  `endpointRequested`. `ModbusMapView` declares all three; `ModbusMapContent` has `endpointOf`. A host that
  sets nothing sees no new menu items.
- **The Viewer's Modbus map stands on the common table.** Path, Table, FC, Access, Type and the rest, with
  *Address* and *Modicon* that do not scroll away; *Name*, *Default*, *Origin* and the new *Decimal* (the
  address counted from 0) are hidden until chosen in the header's menu. It has rows selected and copied, a
  filter with a funnel for the table and the access, and Find. *Copy whole map* writes the same text as before.
  It goes to an address (Ctrl+G, so the Viewer's `goable` is true for it too), says how many read requests
  the selected rows take, and copies paths and addresses.
  `ModbusMapContent` has the new properties `table`, `hiddenColumns` and `pathColumn` and the functions
  `lookup`, `selectionWords` and `addressWords`; `ModbusMapView` has `goable` and `openGoTo`; `TablePane` has
  `pickedNote`, `pickedNoteTip`, `cellTip`, `menuEntries`, `clearFilter`,
  `stay`, `orderWord`, `arrangementKey`, `hiddenAtFirst`, `columnCharacters`, `shortTitles`, `namePrefix`
  and `arranged`.
- **The Viewer's Text mode selects as an editor does.** One selection over all the lines, by a drag (past an
  edge the view scrolls on), Shift+click, double and triple click, the line numbers and the keys (arrows,
  Home, End, Page Up and Down, with Ctrl and Shift); Copy takes exactly it. A click alone puts the caret
  there, the current line's tint follows it, and a wrapped line stays one line in the clipboard. Selected
  lines are no longer tinted whole. `TextPane`'s `anchorLine` and `lastLine` are now the lines of the
  selection's two ends, and `editor` is the caret line's text field while it is on screen. Also repaired:
  after a tab switch a long text could show another line at its top, and a line longer than is shown could
  be cut inside one character.
- **The Plot glides while it follows.** Its right edge used to stand on the newest reading, so the picture
  moved in steps, some twenty a second. Where the GPU draws the curves and the readings come at least every
  400 ms, the edge now moves with the clock, as far behind it as the readings are late, and rests on the
  newest one when reading stops. `TraceView` draws up to 60 frames a second for it, only as many as move the
  picture by a pixel; its `drawn()` signal still comes about twenty times a second. At a span of 10 s with
  four curves the Plot took 24-27 % of one processor core instead of 9-12 %, at a minute 16 % instead of 6 %
  (a 32-thread laptop, D3D11). *All*, a held picture and the software scene graph are as before.
  *Move smoothly* in the graph's menu turns it off (`WatchTraces.glide`, kept with the Plot's look in
  `capture()`; a state without it moves smoothly), and `TracePlot.reducedMotion` does too, so by default
  the system's animation setting. The Plot then steps with the readings and costs what it did. A
  `TraceView` of a host's own has `glide`, on unless it sets it.
- **`FieldActions.reading` says the selected Field's own read is on its way.** Not a write, nor the read back
  after one. The Device tree keeps an endpoint picked meanwhile by it, and selects it when the read has
  ended. A backend of one's own that does not override it says no, and such a pick is refused as before.
- **The Descriptor's model says all a descriptor declares.** `DescriptorTreeModel` has the roles `unit`, `range`
  (an enum's values with their codes too), `step`, `defaultText`, `facts` (all of it as one phrase), `idText` and
  `idWire`. A Service's members stand under two rows, *Request* and *Response* (`kind` is `request` and
  `response`); until now the request's stood directly below it and the reply's nowhere. A reply's member has the
  path `actions/Measure -> Mean`. The copies say the same: TSV has the columns `unit`, `range`, `step`, `default`
  and `id` after `typeName`, JSON the keys of those names, text ends a line with ` · range 0 to 300 V`.
- **The Viewer's Descriptor shows it, in columns.** Name, Type, rw, Unit, Range, Step, Default and ID; any but
  Name can be hidden, moved and sized, and a narrow view gives them up one by one (Range then carries the unit).
  A group's count stands where Type starts; a strip under the tree shows the current row in full. The row's
  menu has **Copy ID**. `DescriptorView` has
  `endpointsShown`, `endpointsAway` and the signal `endpointRequested(path, place)` for a host that shows an
  endpoint in its own panels (`details` and `tree` send the endpoint's path, `watchlist` and `plot` the row's
  own, a member's included), and `DescriptorContent` the invokable `about(index)`.

- **Columns are sized as they should be (CO-2).** A line stands between every two titles before the
  pointer comes near; its zone is about 12 px, the drag starts at the press and the line stays under the
  pointer. Where the columns fill the panel (the trees, the Watchlist, the Batch, Files, Values, the
  Measure table) the two columns beside the line share the room; where the column beside it is already at
  its least the next one gives, and a fixed glyph (`rw`, `#`) rides along. In the Table and the Modbus
  map, which scroll, the column on the left changes. Esc during a drag puts the widths back. The
  descriptor view has the same header. A width is now kept to a 64th of an em (it was a quarter), and a
  glyph column beside the panel's edge may be widened; the saved layouts' format is unchanged.

- **The Viewer's Table mode selects and copies rows.** A drag (past an edge the view scrolls on),
  Shift+click and Ctrl+click select rows; a click alone only marks the cell. Ctrl+C copies the selected rows
  with tabs and no titles (with none selected the cell, as before), Ctrl+Shift+C the same rows with their
  titles, Ctrl+A all rows shown, Esc none; a sort, a filter and a moved column keep the selection of the rows
  still shown. The count under the filter says how many are selected, and while a column is sorted, by which,
  with *Back to file order*. **The first column stays** when the others scroll, the scroll bars stand beside
  the rows. The menu's *Copy row* is now *Copy with titles*.
  `TablePane` adds `stay`, `stayShown` and its keys; a host that read its `view` sees only the columns that
  scroll (the ones that stay are a second view).
- **Details draws one table before and after the first read.** A Field not read yet shows its value table
  with a dash (`–`) where each value will stand (the definition table stays only while the schema is not
  known), so the same rows, folds and cells per line are there when the values come. So does an unread read
  item in the Batch's pane. An unread Field's `values` model now holds its structure: `shape` is true and
  `rowCount()` is 1, where it was 0; ask `shape` before reading "has rows" as "has values".
- **No row of Details goes missing.** Rows hidden while the pane changed from one Field to another could be
  used again and stay hidden, so a table began some rows down with a gap above; `1.0.1` had it too.
- **No row stands twice.** An item chosen before the Batch's pane was opened showed its values twice in the
  pane (`value, factor, value, factor`) until the next choice or run; `1.0.1` had it too.
- **A simple form gives a long name its room.** It is up to 12 em wider where the pane has the room and the
  longest name would be cut.
- **A value once read stays on show** until it is read again, another endpoint is picked or the connection
  ends. After a write, a Command or a Service accepted elsewhere it is muted and italic, with *Read 12:44:44
  · the device may have changed since* (tooltip *A write, a Command or a Service was accepted after this
  read. Read shows the present values.*) and *From the read at 12:44:44.* under the table. Where nothing can
  be kept the line says *No values held · last read 12:44:44*. So it is after a read that fails, every
  member kept, opened or not; and after a write that no read confirms (`1.0.1` showed the definition), so a
  draft never passes for what the device holds.

- **Refused is not failed.** What the device did not take (values, busy, unavailable, not there) is
  *Call refused*, *Execute refused* or *Read refused*; *failed* stays for what ran and did not succeed, and
  for what was never answered. Details and the Batch say the reason from the same table. Texts that changed:

  | Where | Before | Now |
  | --- | --- | --- |
  | Details, status line | `Call failed 12:18:08 · …`, `Execute failed …`, `Read failed …` when the device turned it down | `Call refused 12:18:08 · …`, `Execute refused …`, `Read refused …` |
  | Batch item's pane | `Refused 12:18:08 · request values refused` | `Call refused 12:18:08 · the device does not take these request values` (also `Write refused`, `Execute refused`, `Read refused`; `… failed` for what ran) |
  | Batch status line | `item 3 refused its arguments`, `item 40, device/Serial, was not read` | `item 3 was refused: the device does not take these arguments`, `item 3 failed on the device` |
  | Batch, a value past its range | `Not executed: item 1, factor = 20. …` | `Nothing was sent: item 1, control/Scale.factor = 20. …` |
  | Batch Outcome column | `Refused, changed since` | `Changed` (no error glyph; tooltip `Refused at 12:18:08; its values changed since.`, model role `outcomeTip`) |
  | Batch status line, nothing run | `Not executed yet · 5 items · runs 1 Command · calls 1 Service` | `Not executed yet · runs 1 Command · calls 1 Service` |
  | Batch status line, list changed after a run | the run's words stayed, or `Not executed yet …` | `3 of 5 items not executed yet · Execute Batch sends all 5: …`, `The list changed since the run · Execute Batch sends all 4`, `The list changed since the run stopped · 138 of 169 items not sent` |

- **Details:** the status line stands under the title, above the technical line. The standing sentence
  *Start at the device's defaults where it declares them, else at zero.* is gone from under a request (it
  stays in the technical line's help); the values start as before.

- **A value that can be changed has a frame at rest** (a 1 px outline, in the colour of the selection's
  text on the current row): request values, arguments, a writable Field's and a writing Batch item's
  values. It stays while the owner is busy. Read-only values, responses, array grid cells, and everything
  with changes off or disconnected have none; no size changes with it.

- **Four results, kept apart.** A run of the Batch, and Details, say one of these for what did not
  succeed:

  | Word | Means | Look |
  | --- | --- | --- |
  | `Refused` | the device turned it down | error |
  | `Failed` | it ran on the device and failed there | error |
  | `Unknown` | it was sent and no checked result came: no reply in time, the reply lost, a reply that checked no item | warning (`Theme.warning`) |
  | `Not sent`, `Cancelled` | it certainly never left this computer | muted |

  A write, a Command or a Service with an unknown result *may have run*. A request that changes the
  device (a transfer holding any of the three) is `Unknown` only when its status is
  `OutcomeUnknown`; with any other status it was never handed off. A transfer of reads alone keeps
  its cause, so there `Timeout`, `Cancelled`, `SessionLost`, `MalformedReply`, `TransportError`,
  `CodecError` and `BufferTooSmall` are `Unknown`. The Batch model has the roles `unknown` and
  `outcomeTip`; Details' status map has `warning` beside `failed`. Texts that changed: the item
  words `Outcome unknown`, `No reply`, `No outcome`, `Unavailable` and `Failed` for a whole run are
  `Unknown`, `Not sent` or `Cancelled`; Details says `Write unknown …`, `Execute not sent …` and so
  on where it said `… failed …`.

- **A run of the Batch keeps every item's value.** A write, a Command or a Service in a later
  transfer used to drop the values the earlier transfers had read, while their rows still said
  *Read*. Each value now stays until its item is run again or removed, or the connection ends. A
  change made elsewhere (a Watchlist write, a Command in Details) no longer drops them either: the
  item's pane shows the value muted, with *Read 12:18:08 · the device may have changed since*, and
  the model's role `old` is true.

- **A stopped run of the Batch says why and offers the way on.** A stop by a refusal reads *Item 5,
  control/Reset, was refused: <why>. The run stopped after transfer 1 of 6; items 33-170 were not
  sent.* (two or three items by number, more counted), where it read *Stopped after transfer …*.
  Under it, *Execute items 33-170* sends only what was never sent, and *Execute again from item 5*
  (it was *Execute from item 5*) asks first. The first unsent transfer's heading says *not sent,
  stopped at item 5*, an unsent item's pane *Not sent · the run stopped at item 5*.
- **The question before a repeat** is asked for what a repeat can harm: writes, Commands and
  Services that ran or may have run, the unknown ones first. A repeat that only reads again asks
  nothing. *Execute Batch* asks too, after a run that did not end (items left unsent, or a result
  unknown). A host's own `BatchList` is asked `repeatWords(-1)` before `execute()`.

- **A simple form is no wider than it reads.** In a pane wider than 34 em (about 450 px at 100 %)
  Details and the Batch's item pane stop the title row and the tables at 34 em, at the left, where
  the endpoint is a scalar or a structure of scalars with no enum name past 22 characters (a
  Command's arguments the same; a Service's request and response both). An array, a structure in a
  structure or a longer enum name keeps the pane's width, as before. Decided from the type, never
  from values; the status and technical lines keep the whole width. The provider says it in the
  `selectionInfo` map, `compactForm`; a host's own provider that does not say it changes nothing.
- While a column line is dragged, Type neither hides nor appears by room.

- **A picked Field is read once with changes off too.** One `FieldRead` per selection that holds no
  value; never a write, a Command or a Service, and never over a draft. A check that counts reads, or
  one that wanted the unread table by turning changes off, sees the read on the way (`Reading…`) until
  the device answers.
- **A pick is no longer lost while a Field is being read.** The Device tree keeps the last pick made
  meanwhile (the picks between are dropped) and takes the same route again when the read has ended,
  through the host's `selectionHandler` too; the row shows as picked. While a write, a Command, a
  Service or a Batch is on the way a pick is refused as before; a lost connection or a new descriptor
  drops the kept one.

- **The Batch's list is wider side by side, and its transfer heading stays.** The list takes 60 % of
  the panel (320 to 760 px) where it took half (at most 520); under 720 px nothing changes, and the
  rule still drags. The current transfer's heading stays at the top while the list scrolls.

- **A read's row in the Batch shows the value it brought** (`230.4 V`, `Slow (0)`, a structure's
  summary) where it said *Read*, with *230.4 V · read 12:18:08* on hover; after a change elsewhere
  muted and italic, *… the device may have changed since.* The list model has two new roles, `value`
  and `valueUnit`; a host's own list without them shows the word as before. Writes, Commands and
  Services keep their words.

- **A window's button over a panel gets its click.** With a dialog, a menu or a list open over the Device
  tree, the Watchlist, the Batch or a row of titles, a click whose mouse moved a few pixels was lost: the row
  underneath took the press and began to be dragged. It now stays with the button; `1.0.1` had it too.

## 1.0.1, with SDK 1.0.1 (December 2026)

A correction release: an application changes nothing.

- **The project creator takes any SDK 1.x.** `tools/create_project.py` and
  `examples/structured_client/serve.py` asked for the packages at exactly `1.0.0` and refused SDK
  `1.0.1`. They take any `1.x` now, as `find_package(Telemetry 1.0.0 ...)` does.
- **Device tree:** after a disconnect, one frame drew "Connect to see..." over the rows it replaces.
- **The Inspector's `--check-device`** took a grid row of an array for a part of an element's path and
  refused a board with one.

The pair's SDK is `9a8887b73a881b4aa6cd7ba3fb3e4f910f03722d` (`1.0.1`): it repairs an example and
changes no header, target, export or wire format.

## UX 1.0.0 and the pair moves to SDK 1.0.0 (December 2026)

The library's version is `1.0.0` (was `0.1.0`), and its CMake package `TelemetryUX` is versioned with
`SameMajorVersion` (was `SameMinorVersion`): a consumer that asks for `find_package(TelemetryUX 1.0.0 ...)`
is served by any `1.x` that is not older. The npm package `telemetry-ux` is `1.0.0` and depends on
`telemetry-sdk` `^1.0.0`.

The policy from here: `1.0.x` fixes without breaking the API; `1.1.0` and later add compatible features;
`2.0.0` is the version for an incompatible change.

| Where | Before | Now |
| --- | --- | --- |
| `VERSION`, `package.json`, `lib/CMakeLists.txt` | `0.1.0` | `1.0.0` |
| `find_package(Telemetry ...)` and `find_package(TelemetryUX ...)` in tests, examples, docs | `0.1.0` | `1.0.0` |
| Package versions the tools and tests expect (`telemetry-sdk-1.0.0.tgz`, the SDK's `sdkVersion`) | `0.1.0` | `1.0.0` |
| `.github/release-pair.json`, the four `SDK_EXPECTED_REVISION` defaults of `ci.yml`, `release-pair.yml`, the 15-minute page | SDK `751a23e`, `0.1.0` | SDK `ca2004ee9a7a0dafc0e9c839b8be841b59f42a88`, `1.0.0` (the SDK's own 1.0.0, API frozen) |

The SDK at this revision reports descriptor wire version `[3, 1]` in its installed metadata (was `[3, 0]`); the
Inspector tests that read it expect that.

A consumer that pinned `0.1.0` changes the number in its `find_package` and takes the SDK at `1.0.0`; the
pair is taken together. This entry moves the version and the pin only: no API changes here. The entries
of [doc/History.md](doc/History.md) stay as the record of the earlier versions, with their `0.1.0` labels.

## 1.0.0: the API frozen (December 2026)

From `1.0.0` the surface below is frozen with the SDK's `1.0.0` (the pair named in `.github/release-pair.json`).
The release pair's SDK is `d0722a1b7169032f9378dec0e4ac70716b60ca3a`: `ca2004e` of the entry above plus its documents-only follow-up (same version, same `api/listing.txt`).
The policy is the owner's: `1.0.x` fixes without breaking the API; `1.1.0` and later add compatible features;
`2.0.0` is the version for an incompatible change.

**What is frozen** (source compatibility; every library here is static, so no binary interface is held):

- The QML modules `Telemetry`, `Telemetry.Recording`, `Telemetry.Serial`, `Telemetry.UX` and `TelemetryDark`: their
  public types, and each type's properties, signals, methods and enums. In `Telemetry.UX` that is the facets
  (`PanelFacet` and the facets of the panels), the panels, `Theme` and `Type`; the root-level `property`, `signal` and
  `function` members of the public QML files are part of it.
- The C++ headers the package installs, `PanelProvider`, `WatchTraces` with `append(path, ...)`, and the CMake package
  `TelemetryUX` with its components and targets (`SameMajorVersion`).
- Of `DynamicConfiguratorProvider` only the host API that design section 3.6 of the client's `AC1H_API_DESIGN.md` names:
  `setBinding`, `deviceName`, `setHistory`, `setPresentation`/`presentationProblem`, the project persistence
  (`watchBindings`, `addWatchBindings`, `restoreWatchBindings`, `watchRowFormats`/`setWatchRowFormats`,
  `restoreWatchLimits`), the recording feed and the Log. The provider's other C++ methods are the concrete class's own
  and are not frozen by this entry.
- The npm package `telemetry-ux`, with its `web/*.d.ts` and the `exports` of `package.json`.

**Held by a listing.** `api/listing.txt` lists that surface line by line: the installed `.qmltypes` members of the five
modules (normalised), the `qmldir` type lines (so an internal mark is part of it), the root-level declarations of the
public QML files, `Telemetry.Serial` (from its header), `web/*.d.ts` and the installed header paths.
`tools/api_listing/check.py` regenerates it in the job "Installed Dynamic QML Configurator (Linux)". It fails when the
committed listing is stale, and on a pull request when a line was removed or changed, unless `VERSION`'s major rose and
`MIGRATION.md` changed in the same pull request. Additions pass. Removing or changing a listed line needs a major
version and an entry here; the lines [that may still change](#what-may-still-change) do not.

**What the listing does not guard.** It catches only part of the incompatible interface changes: a change inside a C++
signature that it does not carry (a default argument, a narrowed template, a changed return value of the same type)
passes it. And it says nothing of behaviour: that a compatible interface still behaves compatibly is held by the
regression suites, which stay as important as before: `tests/qml_session`, `tests/qml_life`, `tests/qt_device`,
`tests/qt_connection`, `tests/device_files`, `tests/dynamic_qml_configurator`, `tests/qml_layout`,
`tests/qml_recording`, `tests/qml_package` (the installed package from a consumer's side) and `tests/packages` (every
configuration of the package), with the web and example suites.

**Internal types.** In `Telemetry.UX` the panels' implementation details are marked internal (`QT_QML_INTERNAL_TYPE`, the
installed `qmldir` says `internal`): only the module's own files may name them. Nothing was removed and no file moved;
the 28 are the rows, menus, popups and helpers the panels are made of, listed in `lib/qml/Telemetry/UX/README.md`. A
standalone component a program could use on its own, and everything a host or a test names, stays public.

`QmlElements.md` is frozen with the rest, and its check (`tests/qml_recording`) runs both ways: an undocumented member
fails, and so does a documented one that is gone.

## 1.0.0: an empty modbus.bin is no map, not an invalid one (December 2026)

A behaviour fix made before the 1.0.0 tag, so it is part of 1.0.0; the API is unchanged (`api/listing.txt` does not
move). The SDK's contract is that a device whose Modbus map is off lists `/telemetry/modbus.bin` with 0 bytes, and
that "an empty file is no map" (`DeviceFileConventions.md`, `ModbusMap.md`). The Viewer used to read the empty file
as a broken one and showed "Not a valid Modbus map file: the device publishes no Modbus map" in the warning colour.

| Where | Before | Now |
| --- | --- | --- |
| The Viewer, an empty `modbus.bin` | codec problem "Not a valid Modbus map file: ...", a warning, the file shown as Binary | the Modbus map view says "This device publishes no Modbus map" in the ordinary secondary text colour: a state, no problem, no table |
| A project's kept copy (`ModbusMapFile`) with an empty `modbus.bin` and no descriptor beside it | `unreadable`: "no descriptor is kept beside its modbus.bin" | `absent`, no problem, as with a descriptor |
| A malformed map (too short, wrong magic, a version this program does not read) | the warning "Not a valid Modbus map file: ..." | unchanged |

The device's own state (`modbusMapState`) and the Export dialog already treated an empty file as absent; nothing
changes there. `ModbusMapContent` (not a QML element) gains the read-only property `absent`.

## 1.0.0: a compact recording format, schema version 7 (December 2026)

A change of the recording file made before the 1.0.0 tag, so it is part of 1.0.0; the API is unchanged
(`api/listing.txt` does not move: no header, type or member is added or removed; `TelemetryUX::recording`'s
classes keep every signature). The owner's emulator project of 9 minutes took 424 MB for 2,098,866 samples in
137,809 batches: **about 211 bytes a sample**, of which the value is at most 8. A run's UUID was stored three times
a sample, a time that is the batch's was stored twice, and the primary key of a rowid table is a second B-tree.

**Old projects and old recordings are not supported.** There is no migration and no reader for the old format.
`PRAGMA user_version` is now `7` (was `6`; the application id stays `TLR1`). A file of version 1 to 6 is refused in
plain words and never read, converted or touched: `RecordingStore` fails with "`<name>` is in an older format and is
not converted. Move it away to record.", and `HistoryReader` answers with `HistoryResult::oldPaths` set and
`recordingOldPathsWords()` ("This recording is in an older format and is not read or converted. Record again to see
these values here."; the function and the field keep their names, their words no longer say only "group.name"). A
version this code does not know (8 and up) is refused as unsupported, as before.

| Where | Before (version 6) | Now (version 7) |
| --- | --- | --- |
| A run | `run TEXT`, the 36-character UUID, in every table | `run INTEGER`; the UUID once, in `runs.uuid` |
| `samples` | rowid table `(run, sequence, ordinal, session, field, mono_ns, status, value_status, raw)` + its primary key index + `sample_time(run, session, field, mono_ns, sequence)` | `WITHOUT ROWID` `(run, session, field, sequence, ordinal, status, value_status, raw)`, its key the table: no time, no index beside it |
| A sample's time | `samples.mono_ns`, equal to its batch's `end_ns` in every row | its batch's `batches.end_ns`, found by the sequence |
| `batches` | rowid table + primary key index | `WITHOUT ROWID` `(run, sequence)`; `batch_end` on `(run, session, end_ns)` is kept |
| Bytes on disk a sample, every table and index counted | 215 (the measured mixture of the owner's file: batches of 3, 32, 21, 22 and 1 samples), 216 (78-sample ticks), 270 (only batches of 3) | 36 (mixture), 37 (78-sample ticks), 54 (only batches of 3) |
| Writing 1.5 M samples (99,802 batches) at full speed | 41,500 samples/s, 363 microseconds a batch | 71,500 samples/s, 210 microseconds a batch; in real time at 256 batches/s the queue peaks at 25 frames of 128, as before (40) |

The reads, on one generated recording of 1.5 M samples (the mixture), medians in ms, before and after. The reader
reads a time range from `batch_end` and seeks the samples by key. A session with no gap event asks the samples
alone; with gap events it runs a second statement for them and merges the two by `(t, sequence, ordinal)`, so
one gap event no longer puts every page back on a `UNION ALL` that sorted everything left in range.

| Read | Before | Now |
| --- | --- | --- |
| Opening a file (Catalog, 100 series) | 0.8 | 1.1 (a value's first and last time are the earliest of its first eight readings and the latest of its last eight, so one reading out of order cannot make a file unreadable) |
| Trend, whole run, 1 curve (2 x 1,024 buckets) / 8 curves | 165 / 1,378 | 61 / 488 |
| Trend, a state's changes over the whole run | 249 | 59 |
| Zoomed, every reading of 10 % / 2 % of the run | 80 / 77 | 6.2 / 1.8 |
| Follow poll (the readings after the last one) | 0.79 | 0.66 |
| Next change of a state | 80 | 2.1 |
| Readout at a cursor (`AtOrBefore`) / Measure (`Nearest`) | 39 / 0.29 | 0.42 / 0.47 |
| Every row of one value, 15,001 rows (CSV, Copy values) | 119 | 63 |
| Latest 10 s window | 78 | 1.9 |
| Trend, whole run, 1 curve, **one gap event** in the session (what an ordinary Stop writes) | 147 | 67 |
| Trend, whole run, 1 curve, 49,900 gap events | 2,204 | 616 |
| Follow poll in a session with 49,900 gap events | 0.86 | 0.87 |

A value's first and last time come from the earliest/latest of its first/last **257** readings when one value is read (8 in
the Catalog): a read takes its sequence when it is sent and up to 256 pushes that waited behind it are numbered after
it with their own earlier times (`DynamicWatchlist::makeRoomWaiting()`). A reading further out of time order than
that may be left out of a range read; it is still in the file (`RecordedFrame` says so).

A recording is refused before SQLite opens it when its header says it is one of ours (`TLR1`) of version 1 to 6, or
above 7: the header is read (on Windows its first 100 bytes, elsewhere through SQLite, read-only and immutable, which
keeps the live writer's POSIX locks), so a refused WAL file gets no `-wal`/`-shm` beside it and nothing is
checkpointed into it; a file whose header says 0/0 with a non-empty `-wal` beside it (a writer that died before its
first checkpoint) is asked through a read-only connection. A file made by a newer version says so in its own words (`recordingNewerWords()`: "This recording
was made by a newer version of this program and is not read. Open it with that version."). A file without `batch_end`
is "incomplete" in the reader's words.

`tests/recording/SizeCheck.cpp` holds the size (at most 50 bytes a sample on the mixture and on the 78-sample
shape, the worst case printed) and the refusal of an older file; `ReaderCheck.cpp` holds the reader against a
reference on random recordings with gaps, the plans of the statements it runs and the refusals without a trace;
`recording_bench` repeats the table.

A program that kept recordings of version 6 loses them as readable files: record again. The format is the one
the Telemetry Client opens; its `RECORDING_STORAGE.md` and `HISTORY.md` change with this (see the pull request).

## 1.0.0: a hidden plot draws nothing (December 2026)

A performance fix made before the 1.0.0 tag; the API is unchanged (`api/listing.txt` does not move). A `TraceView`
behind another tab was painted at every size change, and its curves were stroked on the CPU: it asked
whether its GPU layer was *visible*, which Qt answers "no" for every child of a hidden item. In the client a Trend
with a recording behind the Plot's tab cost about 360 ms at each step of a separator.

| Where | Before | Now |
| --- | --- | --- |
| A `TraceView` that is not shown (a tab behind another, a closed panel) | painted at each new size, the curves on the CPU | paints nothing; its state and signals are kept as before, and it is painted once when it is shown |
| A `TraceView` that is shown | the curves on the GPU, or on the CPU with the software scene graph | unchanged |
