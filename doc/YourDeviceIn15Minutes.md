# Your device in 15 minutes

A program of your own for your device: a window that connects to it, shows its values, changes them and draws them. You get a
usual Qt project of nine short files, and every line in it is yours to change. The device answers on the network or on a
serial port. There is no board yet? The installer below builds a thermostat for your computer, and the window works with that.
Or [join the libraries to a project of your own](#join-it-to-a-project-of-your-own): a few lines.

You need Python 3.10 and Qt 6.12 with CMake 3.25, Ninja and a C++20 compiler (the Qt installer brings all three; choose
**Qt Serial Port** and **Qt Canvas Painter** there too; [without the second](#given-to-others) works as well), on Windows or Linux.

## 1. Install the libraries, once

### The archive

1. Take `telemetry-ux-1.16.0.zip` from the [page of the releases](https://github.com/shpegun60/telemetry-ux/releases) and unpack all of it.
2. On Windows double-click `Install.bat` in it. On Linux type `sh install.sh` there.

It says what is missing on this computer and what to do about it, sets up Python on Windows if you say yes, and asks one thing: where the
libraries shall be, `C:\Telemetry` for one. Then it builds them from their sources, which takes some minutes. `PATH` and the
registry stay as they are, and libraries of an earlier version stay whole until the new ones are built. Started once more, it finds them
there, keeps what you chose and builds nothing.

**It never deletes or moves what it did not put there.** It lists every file of its own in `installed-files.json`. A folder with something else in the
place of the libraries, or with a file of yours between them, is refused by name, and stays as it is.

**On this page the libraries are in `C:/Telemetry`.** If you chose another folder, write that one. On Linux it is `~/Telemetry` at first,
and `/home/me/Telemetry` where it stands in a file.
**The commands are typed in the folder of the archive**, the one with `Install.bat`: `telemetry-ux` in it has the program that makes projects.

### With git, by hand

This makes the same, from the repositories, and needs Git. [The next lines](#a-command-prompt-that-knows-qt) come first on Windows. The last command
takes the minutes.

```sh
git clone https://github.com/shpegun60/telemetry-sdk
git -C telemetry-sdk checkout bf00dee4d583d21f817e615991096cf699334505
git clone https://github.com/shpegun60/telemetry-ux
git clone https://github.com/shpegun60/cobs
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output C:/Telemetry --recording-and-serial --cobs-root cobs
```

`/path/to/Qt/6.12.0/kit` is your Qt kit: `C:/Qt/6.12.0/mingw_64` on Windows, `/home/me/Qt/6.12.0/gcc_64` on Linux. `C:/Telemetry` must not be there yet. The
`checkout` line puts the SDK at the revision this UX is released with ([`release-pair.json`](../.github/release-pair.json)). The Telemetry client
finds them by itself in `C:/Telemetry` or `~/Telemetry`; for another folder press *Its folder…* in its window once.

### A Command Prompt that knows Qt

On Windows this comes first in every Command Prompt for this page: the compiler, `cmake`, `ninja` and Qt have to be on its `PATH`. It is
forgotten with the window. (On Linux they are there.)

```bat
set PATH=C:\Qt\6.12.0\mingw_64\bin;C:\Qt\Tools\mingw1510_64\bin;C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;%PATH%
```

Every other command on this page stands on one line and is the same in any terminal. Where there is no `python`, write `py` on Windows and
`python3` on Linux.

**Where things live.** The libraries are once on the computer, in a folder where they can stay. A project is a
handful of small files that point to them. It lives in a folder or a repository of your own, never inside `telemetry-ux`: that
one and `telemetry-sdk` are there to install from.

## 2. Your window, in five minutes

```sh
python telemetry-ux/tools/create_project.py --target qt-device --name Thermostat --output Thermostat --libraries C:/Telemetry
cd Thermostat
cmake --preset here
cmake --build --preset here
```

Now two programs, each in a terminal of its own: the thermostat, in `C:/Telemetry`, and your window, in
`Thermostat/build`. (On Windows without the `./`. Typing `start cmd` opens a second Command Prompt that knows the `PATH` above.)

```sh
./training-device
./thermostat
```

Press **Connect**. Move the slider and look at the temperature follow; press *Warmer*. Stop the thermostat and start it again: the window says
why there is no device, and goes on by itself when it is back.

With a device of your own, type its address and port, or choose *Serial port* and its port there. The names in `Main.qml`
are the thermostat's: the window says which of them your device does not have. To see all that it has, put this panel into the
window for a while:

```qml
        EndpointTreePanel { provider: Device.provider; Layout.fillWidth: true; Layout.fillHeight: true }
```

**In Qt Creator** open `CMakeLists.txt` and choose the preset *Thermostat on this computer*.

### From your own device, at once

A device says by itself what it has. With that, the new project has *its* values from the start, each with what fits it: a number to read, a
slider over the device's own range, a list, a check box, a plot. In the folder of `telemetry-ux` again, while the device runs
and no other program is connected to it:

```sh
python -B C:/Telemetry/sdk/share/telemetry/tools/telemetry_codegen fetch --link tcp --host 127.0.0.1 --port 5577 --identity --output descriptor.bin
python -B C:/Telemetry/sdk/share/telemetry/tools/telemetry_codegen inspect descriptor.bin --table
python telemetry-ux/tools/create_project.py --target qt-device --name Room --output Room --libraries C:/Telemetry --description descriptor.bin --address 127.0.0.1 --port 5577 --allow-writing --fields room/Temperature room/Limit system/Uptime --plot room/Temperature room/Limit
cd Room
cmake --preset here
cmake --build --preset here
```

The first line asks the device and keeps the answer in the file `descriptor.bin`; it changes nothing. The second shows the names. The third makes the
program: write your device's names after `--fields`, and in the place of `--address 127.0.0.1 --port 5577` where it is. The lines here
name the thermostat of this page.

- **Over a serial port** the first has `--link serial --device COM6 --baud 115200` in the place of `--link tcp ...`, the third
  `--serial-port COM6` in the place of `--address ...`.
- **`--plan` at the end of the third** says what every value becomes, and all that is missing on this computer, and makes nothing.
- Without `--fields` the window shows all that the device has, as a tree. Without `--allow-writing` it only shows. With `--examples` it has a class
  in C++ and a script as well, about your device's values. [All that can be chosen](ProjectStarter.md#made-for-your-own-device).

## 3. What is in the project

| File | |
| --- | --- |
| `Device.qml` | the connection, one for the whole program: `Device` in every QML file |
| `Main.qml` | your window |
| `Heating.hpp`, `Heating.cpp` | an example of a class of your own in C++ |
| `Rules.js` | an example of logic in JavaScript |
| `main.cpp` | shows the window; one with a mistake in it shows the mistake, with its file and line |
| `CMakeLists.txt` | a usual Qt project with one line about the device |
| `CMakePresets.json` | the Debug build |
| `CMakeUserPresets.json` | where the libraries are on this computer |
| `.gitignore` | leaves the build and that last file out of git |
| `device/descriptor.bin` | not there at first. Put in, it makes the program one for [only this firmware](#any-firmware-or-only-one) |

### A value, a write, a command

An element names what it is about, a widget uses the element:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
    TelemetryField { id: limit; session: Device; path: "room/Limit" }
    TelemetryCommand { id: restart; session: Device; path: "system/Restart" }
```

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
            Slider {
                id: slider
                property var held // while it is pulled: the device gets the place where it is let go, not those on the way
                from: limit.low ?? 0; to: limit.high ?? 1; stepSize: 0.5; value: limit.wanted ?? 0
                enabled: limit.writable && limit.value !== undefined
                onMoved: { if (pressed) held = value; else limit.write(value) }
                onPressedChanged: {
                    if (!pressed && held !== undefined && held !== limit.wanted) { last = limit; limit.write(held) }
                    held = undefined
                }
            }
            Label { text: (slider.held ?? limit.text) + " " + limit.unit }
```

**The slider writes when you let it go, not on the way there:** pull it too far by mistake and back, and the device hears only of the place
where you stopped. A key writes each step. The number beside it goes along meanwhile.

**A button runs a Command with `restart.press()`:** where the device wants a person asked first, or where the last one may have run already, it asks, and else it sends at once. What
your program sends by itself, from a `Timer` or one after another, is `restart.execute()`, which asks nobody.

The device says the range and the unit; the values are read by themselves, twice a second. `last` is a property of the window: the
line under the buttons says what became of the thing used last. Show the unit beside the number: see
[any firmware, or only one](#any-firmware-or-only-one). Everything an element has is in
[A device's program in QML](QmlElements.md).

### A calculation in C++

`Heating` reads the limit, adds half a degree and writes it. It asks by the same names:

[`Heating.cpp`](../examples/qt_device/Heating.cpp):

```cpp
	// connection() goes past allowChanges, which the elements in QML ask by themselves: ask it here.
	if (!session->allowChanges()) return say("This program does not change the device.");
	say({}); // what was said of the time before
	const auto limit = session->connection()->endpoint("room/Limit");
	limit.read<float>(this, [this, limit](const auto& now) {
		if (!now) return say(now.problem());
		limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
			// The log hears of the elements by itself, and of this from here.
			if (answer) session->log()->add("Half a degree more", "Heating");
			else session->log()->error(answer.problem(), "Heating");
		});
	});
```

**The first line belongs into every function that writes or calls.** `allowChanges` in `Device.qml` is the program's word whether it may
change the device. The elements and the panels ask it by themselves; `connection()` is the bare connection and does not.

`problem()` says in words why something was not done: "the device does not take this value". A write that was cut off *may* have been
done, and is never repeated by itself. A name with a mistake is in the program's output (*Application Output* of Qt Creator), also when nobody looks
at the answer. In QML:

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
    Heating { id: heating; session: Device }
```

### A script

[`Rules.js`](../examples/qt_device/Rules.js):

```js
function mood(temperature, limit) {
    return temperature === undefined || limit === undefined ? "" : temperature < limit ? "below the limit" : "above the limit"
}
```

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
        Label { text: Rules.mood(temperature.value, limit.value) }
```

### What happened

`Device` keeps a log by itself: the connection, every write and every call, and why one was refused. The panel at the bottom of the window
shows it. Type into its filter what you look for, `refused` or `13:12`; `folded: true` makes it one line.

[`Main.qml`](../examples/qt_device/Main.qml):

```qml
        TelemetryLogPanel { log: Device.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
```

Your own lines go there too: `Device.log.add("Started by hand")` in QML and in `Rules.js`, and in C++ as in
[`Heating`](#a-calculation-in-c). `add`, `warning` and `error` say how bad it is.

**An alarm** says what is wrong as long as it is, and since when. In `Main.qml`, beside the elements:

```qml
    TelemetryProblem {
        log: Device.log; severity: Telemetry.Error; source: "Room"
        when: temperature.value > 28
        text: "Too hot: " + temperature.text + " " + temperature.unit
        fixText: "Lower the limit"; onFix: limit.write(20) // runs when it is pressed, not before
    }
```

and a button that counts what is wrong, in the bar on top, in the place of its line:

```qml
        TelemetryConnectionBar {
            session: Device; Layout.fillWidth: true; links: [SerialLink {}]
            TelemetryProblemsButton { log: Device.log }
        }
```

A press on it shows the list, with *Lower the limit* on the line. More: [the log, and what is wrong now](QmlElements.md#the-log-and-what-is-wrong-now).

### The device's files

A device that offers its logs or settings as files has them in `Device.files`. They are the page *Files* of the window, beside the plot. In
`Main.qml`, which imports `Telemetry` already:

```qml
            RowLayout {
                spacing: 0
                TelemetryFilesPanel { files: Device.files }
                TelemetryFilesTabs { files: Device.files }
            }
```

The first is the list. The second is what is opened from it: double-click a file, and it is there, as a table, as text or as bytes. Both fill what
room there is; no size has to be written. In a narrow window the list becomes the first of the tabs by itself, and the two lines stay as they are.

*Download…* saves a file where you say: in the list those you chose, on an open file that one. A copy of each file you open stays on this computer, in the
program's own folder; *Show in folder* in the `⋯` menu leads there. Change it with another program if you like: the device's file then opens beside
your copy, never over it. [To bring it back to the device](#change-a-file-and-back-to-the-device) is the next part.

Each device has a folder of its own there, by its name and its ID. The copies of one without an ID are under the port or the address, and all the program
can say is that a copy may be another board's: [which device it is, and how it gets an ID](QmlElements.md#which-device-it-is).

| Key | |
| --- | --- |
| Enter, Ctrl+S | open, or download, what is chosen in the list; Shift and the arrows choose several |
| F6 | from the list to the open file, and back |
| Ctrl+Tab, Ctrl+W | the next file, close this one |
| Ctrl+R, Ctrl+S | read the open file again, download it; with edits in it, save them |

**Your board's file is not in the list?** Having it is not enough: the firmware has to offer it, under the name that people see.

```cpp
static std::array<std::byte, 4096> eventBytes;           // where your firmware keeps its log
static resource::BytesFile events{eventBytes};           // bytes in memory; for a flash or a card a class of yours with size() and read()
static tcp::DeviceServer<model, {.files = 2}> server{    // how many files the firmware offers
    resource::file(telemetry::protocol::identity::path, identity),
    resource::file("/logs/events.csv", events)};
```

A text is given as its bytes: `resource::BytesFile events{std::as_bytes(std::span(text))};`. More of that is in one place: [how a firmware offers a file](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/Resources.md).

| I want | Write |
| --- | --- |
| the copies somewhere else | in `Device.qml`: `files.folder: "D:/bench/devices"` |
| no copies: files are only downloaded, not opened | in `Device.qml`: `files.folder: ""`, and leave out the line `TelemetryFilesTabs` |
| a button that fetches one file | `Button { text: "Save the events"; onClicked: Device.files.download("/logs/events.csv", "D:/bench/today.csv") }`. It replaces what is there |
| to say why there is no list | `Label { text: Device.files.problem }` |

What was saved, and where, is a line of the panel *Log* at the bottom of the window. A download that failed is there too, and among the problems,
with *Try again*.

### Change a file, and back to the device

The thermostat has its settings as a file. `Device.qml` says `allowChanges: true`, so all of this is in your window already, without a new line.

1. Open `/cfg/settings.csv` by a double click. Write `23.00` in the place of `21.50`, with any other program (*Show in folder* in the `⋯` menu leads to your
   copy) or here: the pencil above the table, *Edit the bytes…* under the mouse, shows the bytes. Click the `2` of `21.50` in the column *Text*, at the right,
   type `23.00` over it and save with the disk or Ctrl+S. **The file has to stay as long as it is**: a device cannot change the length of one.
2. Press the arrow that leads up, *Write settings.csv to the device…* under the mouse; the `⋯` menu has it too. It asks, every time: "limit: 21.50 on the
   device, 23.00 in your copy". Nothing was sent until then. Press *Write to the device*, and the slider moves.
3. What the device had is kept on this computer. *Earlier versions…* in the `⋯` menu shows it, and *Make it your copy* puts it back into your copy; to
   the device it goes as before, by the button.

Write `31.00`, and the thermostat refuses it: the window says so, and the device has what it had. Move the slider while a changed copy waits: now the device's
file is another one than your copy was read from, as when a colleague was there, and you are asked what then. Nothing is written by itself, and nothing
again: [what is asked, and what there is when a write ends badly](QmlElements.md#a-copy-back-to-the-device).

| I want | Write |
| --- | --- |
| a button that writes one file | `Button { text: "Write the settings"; onClicked: Device.files.write("/cfg/settings.csv") }`. It asks too. What goes is your copy, so the file has to have been opened once; until then a press says that |
| nobody writes a file while it is too warm | in `Main.qml`, beside the elements: `Binding { target: Device.files; property: "writeBlocked"; value: temperature.value < 28 ? "" : "it is too warm, or not known how warm" }`. The arrow is grey then and says it. Not in `Device.qml`: the name `temperature` is none there, and nothing would be held back |
| values are changed here, and files never | in `Device.qml`: `files.writeBlocked: "the files are only looked at here"` |
| nothing is changed here at all | in `Device.qml`: `allowChanges: false`. Then no word of writing is in the window |

**In your firmware** such a file is a class with `size()`, `read()` and `write()`. Collect what comes, and take it with the last piece of it: then a line that
is cut in the middle leaves the old file whole. The thermostat does it so, in [`Device.hpp`](../examples/training_device/Device.hpp), `SettingsFile`. One that
outlives the power has `save()` as well.

### Make it yours

How long the thermostat has been on is `system/Uptime`. An element for it, beside the others in `Main.qml`:

```qml
    TelemetryField { id: uptime; session: Device; path: "system/Uptime" }
```

and a line in the window, under the temperature:

```qml
        Label { text: "on for " + uptime.text + " " + uptime.unit }
```

Build and start it again. To connect at the start, without the button, a line in `Device.qml`:

```qml
    autoConnect: true
```

It connects where it was connected last.

**While it runs.** Qt Creator's *QML Preview*, over the Debug build that the preset makes, shows a changed number,
colour or text in the running window at once. A new element makes the window anew; the connection stays, for it is in
`Device.qml` and not in the window. A changed `.js` or C++ file wants a start.

## 4. What is ready

Each goes into `Main.qml` with a line.

| I want | A line |
| --- | --- |
| where the device is, and a button | `TelemetryConnectionBar { session: Device }` |
| what changed in a firmware the program refuses; the bar has it inside | `TelemetryRefusal { session: Device }` |
| a value, a slider | `TelemetryField { session: Device; path: "room/Limit" }` |
| a button that calls the device | `TelemetryCommand`, `TelemetryService { session: Device; path: "system/Restart" }`, and `press()` in its `onClicked` |
| what happened, with the reasons | `TelemetryLogPanel { log: Device.log }` |
| what is wrong now, with a count | `TelemetryProblemsButton { log: Device.log }`, or the list: `TelemetryProblemsPanel { log: Device.log }` |
| a plot of the last ten minutes | `TelemetryPlot { session: Device; paths: ["room/Temperature"] }` |
| values for hours and weeks, in a file, and a window for them | `TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPanel`: [What was recorded](#what-was-recorded) |
| samples of a signal, lines of a spectrum | [`TelemetryArray`, `TelemetryArrayPlot`](QmlElements.md#telemetryarray-and-telemetryarrayplot) |
| everything the device has, as a tree | `EndpointTreePanel { provider: Device.provider }` |
| all about the one chosen there, and its editor | `EndpointPanel { provider: Device.provider }` |
| a table of values, read by themselves | `WatchlistPanel { provider: Device.provider; collapsible: false }` |
| several changes, sent together | `BatchPanel { provider: Device.provider }` |
| the device's files, each opened in a tab | `TelemetryFilesPanel { files: Device.files }`, and beside it `TelemetryFilesTabs { files: Device.files }` |

### What was recorded

**A plot remembers ten minutes, a recording weeks.** `TelemetryPlot` keeps the last ten minutes in memory. For more, let the program record: the
values go into a file on this computer, and are there after a restart too.

In `CMakeLists.txt` one word more in each of the two lines, `qml_recording`:

```cmake
find_package(TelemetryUX 1.16 CONFIG COMPONENTS qml qml_serial qml_recording)
target_link_libraries(thermostat PRIVATE TelemetryUX::qml TelemetryUX::qml_serial TelemetryUX::qml_recording)
```

In `Main.qml` one import more, and two lines beside the other elements:

```qml
import Telemetry.Recording

    TelemetryRecorder { id: recorder; session: Device; file: "room.sqlite"; paths: ["room/Temperature", "room/Limit"]; active: true }
    TelemetryHistory { id: past; recorder: recorder }
```

and where you want to see it in the window:

```qml
        TelemetryHistoryPanel { history: past; paths: ["room/Temperature"] }
```

The first writes: each of its `paths` once a second (`interval: 200` for five times a second), whenever the device is connected. The second says
which file is meant. The third is the window: it fills what room there is, no size has to be written. **Its `paths` are only what is drawn at
first:** *+ Value* draws anything else that was recorded; untick it there to take it off. The file stays as it is.

**Before you leave it alone over night,** look at the end of the line: it says *Recording*. A path that the device has not is named in words. If the
device has none of them, the panel says so in its middle, and nothing is recorded. A loose cable does not end the night: a device that went is looked for
by itself, and the bar says for which one, with *Stop looking*. `reconnectInterval` in `Device.qml` does that every two seconds, whatever the program is at. With
`reconnect: TelemetrySession.WhileRecording` in the place of that line it is looked for only while something is recorded, soon at first and then with ten seconds between two tries.

**A run** is from the start of recording to its end, mostly from one start of the program to its end. The newest is shown, and it grows while you
look. The button with its time, *Today 14:02 ▾*, lists the others. If the cable comes off, or the disk is full for a while, the same run goes on
afterwards. The time between is a band with its reason, *Not recorded 14:20–14:24, 4 min: no connection*; where it is narrow, point at it. What came
before is safe, what was missed is lost. A device is known by its ID; one that says none is taken for the same one at the same port or address,
and the band says that it may be another. A run that is *cut short* was not ended: the program or the computer stopped, or the disk was full to the end. All until then is there.

**A silence while the device is connected is a band too,** *nothing came*, once it is longer than five seconds and than three readings are apart: the computer slept, or the
program stood still. A shorter one is a straight line, and so is the time your device takes for one answer, which is its own pace. In the CSV the times of two rows lie that far apart; nothing marks it there.

**A day of a week** is a press on its name under the graph. Page Up and Page Down go to the day before and after.

**The picture of a disk** saves readings as CSV, never over a recording. Every one of them, however far you are zoomed out:

| In its list | What goes into the file |
| --- | --- |
| What is in view | the values drawn, from the left edge of the graph to the right one: press a day first, or zoom in |
| The whole run | the values drawn, from its first reading to its last |
| The whole run with all its values | also those that are recorded and not drawn |

The list says how many rows it will be. **A spreadsheet opens 1,048,576 of them:** one value or ten, once a second, are twelve days; for more, save a day
at a time. In Excel use *Data > From Text/CSV*, not a double-click: that one takes the comma and the decimal point as your Windows writes them.
The file is UTF-8 with its mark, has commas between the columns and a decimal point. A row has its date and time; where nothing was recorded there is no
row.

| Key, on the graph | |
| --- | --- |
| Left and Right, + and − | move, zoom; the wheel and a drag do the same |
| 1 to 4 | the four spans over the graph, 4 is all of it |
| D, Page Up, Page Down | the whole day one looks at, the day before, the day after |
| Enter | the *reference*: from here. Then Shift+Left and Shift+Right move the cursor, or point with the mouse |
| Shift+Enter | the *end*: to there. *Measure* (M) and the disk now take what is between; Esc takes the two away |
| F6 | from the first line to the graph, and back |

**Where the file is, and how large.** `"room.sqlite"` alone is in the program's own data folder; the list of runs says where, with *Show in
folder*, how large it is and how much a day adds. Six values once a second are about 17 MiB a day, 6 GiB a year. Nothing is ever deleted by itself.
For a program that runs for months, a file for each of them (`window` is the id of your window):

```qml
    property string month: Qt.formatDate(new Date(), "yyyy-MM")
    Timer { interval: 60000; repeat: true; running: true; onTriggered: window.month = Qt.formatDate(new Date(), "yyyy-MM") }
    TelemetryRecorder { id: recorder; session: Device; file: "room " + window.month + ".sqlite"; paths: ["room/Temperature"]; active: true }
```

The panel then shows this month. An older one is another history, in the last row of this table:

| I want | Write |
| --- | --- |
| to record only during a test | `active: test.checked`, with `Switch { id: test; text: "Record" }` |
| a button that saves everything, without a question | `Button { text: "Save the run"; onClicked: past.saveValues("D:/bench/room.csv") }` |
| to say in a line of mine that it does not record | `Label { text: recorder.problem }` |
| only the graph, without the first line | `TelemetryHistoryPlot { history: past; paths: ["room/Temperature"] }` |
| a file that is there: of last month, of another program | `TelemetryHistory { id: old; file: "D:/bench/monday.sqlite" }` and `TelemetryHistoryPanel { history: old }` |

When the file cannot be written, the panel says so in red, with what to do; so do the panel *Log* and *Problems*. It is tried again every 10 seconds.
Afterwards a line says what is missing, until you put it away.

## 5. What a person at the window sees

| | The bar says | The values |
| --- | --- | --- |
| nobody answers | why, "Connection refused" for one, and "Trying again…" until it does | the last ones stay, and nothing can be changed |
| the device was there and is gone | why, and "Looking for Thermostat on COM6…" until it is back, with *Stop looking* | the same |
| another program has the device | "Another program is using this device, it seems", and what to do | the same: a device talks with one program at a time |
| the port is gone | "The computer does not list this port now" | the same |
| connected | "Connected to Thermostat" | as they are read |
| connected, and a name is not there | under it, "This device has no room/Limit" | nothing new comes for that one, the others go on |
| a firmware the program does not work with | "Refused by this program", and under it [what changed](#another-firmware-comes) | none was read, and nothing can be changed |

Nothing is written while the device is away, and nothing is sent later: a control that cannot act is grey. There are no
passwords: whoever sits at the window may do what the window offers. A program without `allowChanges: true` in `Device.qml` only
shows: its controls are grey, and its C++ asks before it writes, as [`Heating`](#a-calculation-in-c) does.

## Join it to a project of your own

Nothing of the project above is a requirement. `telemetry_program()`, `Device.qml` and `showWindow()` are there to save lines; a program
without them works the same. The lines below stand in [`examples/into_your_program`](../examples/into_your_program/README.md) too, a file for each.

### A new project from Qt Creator

*File > New Project > Qt Quick Application*, called `MyWindow` here. In `CMakeLists.txt`, after the line `find_package(Qt6 ...)`:

```cmake
list(APPEND CMAKE_PREFIX_PATH "C:/Telemetry/sdk" "C:/Telemetry/ux")
find_package(TelemetryUX 1.16 CONFIG REQUIRED COMPONENTS qml_serial)
```

and at its end:

```cmake
target_link_libraries(appMyWindow PRIVATE TelemetryUX::qml_serial)
```

The first line says where the libraries are on your computer, and is right while you alone build the project;
[for one that others build too](#a-project-that-others-build-too) the folders stand in a file of each computer. (`qml_serial` is the network and
the serial port. `qml` in both places is the network alone.) In `main.cpp` the style, before the line `QQmlApplicationEngine engine;`:

```cpp
    QQuickStyle::setStyle("TelemetryDark");
```

with `#include <QQuickStyle>` on top. In `Main.qml` one more import, and inside the window the connection and a value:

```qml
import Telemetry
```

```qml
    TelemetrySession {
        id: device
        host: "127.0.0.1"; port: 5577
        autoConnect: true
        reconnectInterval: 2000 // gone, it is looked for again
    }
    TelemetryField { id: temperature; session: device; path: "room/Temperature" }
```

And a line that shows it, where you want it to stand. The wizard's window is full but for its foot: there write `footer: ` before it.

```qml
    Label { text: device.connected ? temperature.text + " " + temperature.unit : device.problem }
```

Over a serial port this stands in the place of the line with `host`, and `import Telemetry.Serial` beside the other import:

```qml
        link: SerialLink { portName: "COM6"; baudRate: 115200 }
```

That is all: no path to QML files, no plugin to copy, nothing to register. (So that Qt Creator's editor knows the types too, add
`IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}"` to `qt_add_qml_module()`.) To give it to others,
[as above](#given-to-others).

### A project that is there already

The same lines. It needs Qt 6.12. C++20 comes with the library, also when the project says `CMAKE_CXX_STANDARD 17`. A program with a
style of its own leaves the line with `setStyle` out: the elements work in every style, the panels were only designed in this one.

### A project that others build too

Leave the line with the folders out of `CMakeLists.txt`: they are other ones on every computer. Each of you has them in a file
`CMakeUserPresets.json` beside it instead, and `.gitignore` names that file:

```json
{
  "version": 6,
  "configurePresets": [
    { "name": "here", "generator": "Ninja", "binaryDir": "${sourceDir}/build",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug",
                          "CMAKE_PREFIX_PATH": "C:/Telemetry/sdk;C:/Telemetry/ux;C:/Qt/6.12.0/mingw_64" } }
  ],
  "buildPresets": [ { "name": "here", "configurePreset": "here" } ]
}
```

Then `cmake --preset here` and `cmake --build --preset here`, or choose the preset in Qt Creator.

### The libraries inside your repository

As submodules they are built with your program, at the revision your repository names, and nothing is installed:

```sh
git submodule add https://github.com/shpegun60/telemetry-sdk third-party/telemetry-sdk
git submodule add https://github.com/shpegun60/telemetry-ux third-party/telemetry-ux
git submodule add https://github.com/shpegun60/cobs third-party/cobs
```

Put `telemetry-sdk` at the revision of step 1. In `CMakeLists.txt` this stands in the place of the first two lines, the one with the folders and
`find_package(TelemetryUX ...)`; the rest is as before:

```cmake
set(TELEMETRY_COMPONENTS qt_connection qt_serial_transport)
set(TELEMETRY_UX_BUILD_SERIAL ON)
set(COBS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third-party/cobs")
add_subdirectory(third-party/telemetry-sdk)
add_subdirectory(third-party/telemetry-ux)
```

Without a serial port: `set(TELEMETRY_COMPONENTS qt_connection)`, `set(TELEMETRY_UX_BUILD_QT_CONNECTION ON)`, no `cobs`, and `qml` for
`qml_serial`.

### A program without QML

A window of Qt Widgets, or none at all, needs the SDK alone. *Qt Widgets Application* of Qt Creator, called `MyWidgets`; in
`CMakeLists.txt` after `find_package(Qt6 ...)`, and at its end:

```cmake
list(APPEND CMAKE_PREFIX_PATH "C:/Telemetry/sdk")
find_package(Telemetry 1.4 CONFIG REQUIRED COMPONENTS qt_connection)
```

```cmake
target_link_libraries(MyWidgets PRIVATE Telemetry::qt_connection)
```

In `mainwindow.h`, after `#include <QMainWindow>`, and after `Ui::MainWindow *ui;`:

```cpp
#include <integration/qt/ConnectionSession.hpp>
```

```cpp
    telemetry::integration::qt::ConnectionSession device;
```

In `mainwindow.cpp`, at the end of the constructor, with `#include <QLabel>`, `#include <QStatusBar>` and `#include <QTimer>` on top. The value stands
in the status bar, which a new window has room in as well as one that is full already:

```cpp
    auto *temperature = new QLabel(this);
    statusBar()->addPermanentWidget(temperature);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, temperature] {
        if (!device.ready() && !device.connecting()) // not there yet, or gone: it is looked for again
            device.connectTcpReference("127.0.0.1", 5577);
        device.endpoint("room/Temperature").read<double>(this, [temperature](const auto &now) {
            temperature->setText(now ? QString::number(now.value(), 'f', 1) : now.problem());
        });
    });
    timer->start(500);
```

Over a serial port, with the component and the target `qt_serial_transport` beside `qt_connection` and
`#include <integration/qt/SerialTransport.hpp>`, this stands in the place of the line with `connectTcpReference`:

```cpp
        {
            auto serial = std::make_unique<telemetry::integration::qt::SerialTransport>();
            serial->setTarget("COM6", 115200);
            device.connectTransport(std::move(serial));
        }
```

Pull the cable and put it in again: twice a second the program looks whether the device is there, and the number is back by itself.
(A program for [only one firmware](#any-firmware-or-only-one) says `&& !device.refusedDevice()` in that line too: a device it refuses is refused
again.)

Reading, writing and calling by names in C++ is told whole in the SDK's
[Values by name in a Qt program](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/QtByName.md), and how such a program is made for
[only one firmware](#any-firmware-or-only-one) in its
[Types of its device](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/DeviceTypes.md).

## By hand, always

No window is the only way to any of this.

| What | By hand |
| --- | --- |
| a project | `tools/create_project.py`, [from your device's own values](#from-your-own-device-at-once) or as it stands, or [a new one of Qt Creator's](#a-new-project-from-qt-creator) and a few lines |
| the device's description, a small file `descriptor.bin` | one of the two commands below, or copy the file you have. In the folder `device` of a project it makes the program one for [only this firmware](#any-firmware-or-only-one) |
| the code of a client for a program without Qt, or for a microcontroller | `CreateClientCode.bat` in `telemetry-sdk`, a window for Windows ([about it](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/codegen/CreateClientCode.md)), or the third command |

```sh
python ../telemetry-sdk/tools/telemetry_codegen fetch --link tcp --host 127.0.0.1 --port 5577 --output device/descriptor.bin
python ../telemetry-sdk/tools/telemetry_codegen fetch --link serial --device COM6 --baud 115200 --output device/descriptor.bin
python ../telemetry-sdk/tools/telemetry_codegen generate device/descriptor.bin --targets cpp --namespace thermostat --output thermostat-client
```

They stand here as they are typed in the project's folder, with `telemetry-sdk` beside it. The first two only read; no other program may
be connected then. A program for any firmware does not need the description. One for only this firmware has it in the project, and the code
of such a client is made from it; after a new firmware it is fetched again the same way.

**A program that came from git** has no `CMakeUserPresets.json`: git leaves it out, for it says where the libraries are on one computer. This
writes the one of yours, and no other file:

```sh
python ../telemetry-ux/tools/create_project.py --here . --libraries C:/Telemetry
```

## Any firmware, or only one

A program works with any firmware of its device, or with only one. This project begins with any.

| Works with | |
| --- | --- |
| **any firmware** | Still runs after a firmware change; shows what is missing. Cannot see that a unit changed |
| **only firmware 1.0** | Refuses any other firmware: update the program after each new one. Finds wrong names in C++ |

**Any firmware** is right for a program that other people get, and for devices that do not all have the same firmware. When in
doubt, stay with it: you can change over later, and back. When a new firmware gives `room/Limit` in K where it was in °C, the 25 in
your code becomes 25 K, and nobody says so. So show the unit beside each number, as `Main.qml` does.

**Only one** is right for your own bench, for a program that goes out together with its device, and where a number taken in another unit
would do harm. It costs a new build after every firmware that describes itself otherwise: one more value is enough.

### For only this firmware

Put the device's description into the project and build. The program has to be closed: the device talks with one at a time.

```sh
python ../telemetry-sdk/tools/telemetry_codegen fetch --link tcp --host 127.0.0.1 --port 5577 --output device/descriptor.bin
cmake --build --preset here
```

Over a serial port it is the second command under [by hand](#by-hand-always). That is all: no file of yours changes, `telemetry_program()` finds
the new one, and git takes it. (It needs Python 3.10 to build now. In a project that has no `telemetry_program()` write
`telemetry_device_types(<your target>)`; with it that line is not needed, for the one calls the other.)

- The program compares the description at every connection, before it reads anything. It is the description that counts, not the number: a firmware 1.1
  that describes the same values is taken too.
- The build looks at the names in your QML, C++ and JavaScript, and warns of one that the device does not have, with file and line.
- In C++ the device is a class, `thermostat::Device`, called after the program. A wrong name does not compile, nor does a write to a value
  that can only be read. The whole of `Heating.cpp`, if you like it better so:

```cpp
#include "Heating.hpp"
#include <thermostat/Device.hpp>

void Heating::warmer()
{
	if (!session->allowChanges()) return say("This program does not change the device.");
	say({});
	const thermostat::Device device(*session->connection());
	device.room.Limit.read(this, [this, device](const auto& now) {
		if (!now) return say(now.problem());
		device.room.Limit.write(this, now.value() + 0.5F, [this](const auto& answer) {
			say(answer ? "done" : answer.problem());
			if (answer) session->log()->add("Half a degree more", "Heating");
			else session->log()->error(answer.problem(), "Heating");
		});
	});
}
```

**Back to any firmware:** take the folder `device` away and build. Only C++ written with `thermostat::Device` has to be changed back.

### Another firmware comes

Try it: stop the thermostat, and start it with its next firmware, where the limit is in kelvin.

```sh
./training-device 5577 next
```

The window refuses it. No value was read and nothing was changed, and it does not try again by itself. Under the bar stands what
is otherwise, before anything can be pressed:

| Field | Changed | Was | Is now | What to do |
| --- | --- | --- | --- | --- |
| room/Limit | Unit | °C | K | Check your numbers; the build shows where |
| room/Limit | Range | 5 to 30 | 279 to 303 | Check your numbers; the build shows where |

In a longer table what breaks your code stands first: values that are gone, or have another type or access. Then comes what builds as before and means
something else: a unit or a range, as here, or members of a struct that changed places, for numbers in braces land in others then. Both are in the warning colour. The rest asks little:
another default or step, a new value.

Then one of the three; each replaces `device/descriptor.bin` and no other file:

1. **The button there, *Save the new description*.** Close the program and build it again.
2. **The two commands above**, once more, with the program closed.
3. **By hand:** copy a `descriptor.bin` you have over the one in the project, and build. The Telemetry client saves it from the device's files.

The build then names each place that uses what changed:

```
Main.qml:14: warning: room/Limit is in K now, was in °C
```

It says so until a build succeeds, and only in the folder where the program was built before: in a new one, after `git clone` or for a
Release, only what is gone is told. So build there first, look at the places, and then commit. What is gone or has another type does not compile
in C++ that uses `thermostat::Device`. The build does not see a name that is put together while the program runs, nor what your code does with a
number it has read.

The program that is built then refuses the firmware before it. Is the old firmware back in the device? Press *Connect*: the program as it was works.

*Save* is there in the Debug build, which knows where its project is; the full path stands beside it. If the project was copied, build the copy first:
the old program saves to the old place. **A program you gave away has no *Save***. It shows what changed, and says that it takes a newer version of the program
or the firmware it was built for.

## Given to others

Build a Release beside the Debug one, and gather what it needs. On Windows:

```bat
cmake --preset here -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
mkdir build-release\give
copy build-release\thermostat.exe build-release\give
windeployqt --skip-plugin-types qmltooling --qmldir . --qmlimport C:/Telemetry/ux/lib/qml build-release\give\thermostat.exe
```

The folder `build-release\give` holds everything: about 140 MB, and a double click on `thermostat.exe` starts it on a computer with no Qt.
`--skip-plugin-types qmltooling` leaves out the plugins for a debugger, which can bring a part of Qt Quick 3D, under the GPL as
the next one is.

The curves of a plot are drawn with Qt Canvas Painter, a part of Qt that is
[under the GPL, version 3, or comes with a bought Qt](https://doc.qt.io/qt-6/qtcanvaspainter-index.html#licenses-and-attributions),
and every window built on UX carries it, one without a plot too. Inside your own firm you may use such a program as it is.
If you give it to others, a customer with the device for one, then either its source is open to them under the GPL, or you
buy Qt, or you build UX without that part: `--without-canvas-painter` after `Install.bat --to C:\Telemetry`, or at the end of the `install_packages.py` line above,
or `-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF` where you build UX yourself. Nothing else that UX uses has such terms: UX
and the SDK are under the MIT licence, and the other parts of Qt also under the LGPL, whose terms are Qt's to explain
([Qt Licensing](https://doc.qt.io/qt-6/licensing.html)); this page is no legal advice.

Without it the processor draws the curves. They look the same, but the plot moves on in steps, twenty a second at most,
where it otherwise glides (its menu has no *Move smoothly* then), and the program stands still while they are
drawn. On a laptop, with a minute in view and a plot of 1200 x 600, that is 2 to 6 ms a frame for one to sixteen curves with
a reading every 10 ms. With a reading every 100 ms each curve is a real line, and it takes longer: 5 ms for two curves,
10 for four, 24 for eight, 80 for sixteen, and about twice as much in a plot twice as wide and as high. Up to four
curves (two in the large one) that fits between two pictures of a 60 Hz screen; from eight on the window begins to lag,
and with sixteen lively ones it is slow to use ([what was measured](../tests/plot_speed/README.md#what-was-measured)).

## Git, and a colleague

Everything goes into git but the build and `CMakeUserPresets.json`, which `.gitignore` leaves out. `CMakeLists.txt` says which version of UX
the project needs. A colleague installs the libraries as in step 1 and makes that one file, with the folders of their computer:

```json
{
  "version": 6,
  "configurePresets": [
    { "name": "here", "inherits": "debug",
      "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Telemetry/sdk;C:/Telemetry/ux;C:/Qt/6.12.0/mingw_64" } }
  ],
  "buildPresets": [ { "name": "here", "configurePreset": "here" } ]
}
```

`device/descriptor.bin`, where the project has one, goes into git too: a colleague builds with it and needs no device. Nothing in it is of your
unit alone, neither its number nor its name. When two people changed it, git cannot merge the two: take the one that the device has now, and build.

## A second device

A second file like `Device.qml`, `Hall.qml`, named in the same line of `CMakeLists.txt`, and a bar of its own that remembers under a
name of its own:

```cmake
telemetry_program(thermostat CONNECTION Device.qml Hall.qml)
```

```qml
        TelemetryConnectionBar { session: Hall; category: "Hall" }
```

For [only one firmware](#any-firmware-or-only-one) each has its description, and now each session says which is its own. The first is called after
the program, any other after its folder; the line of CMake stays as it is.

| Description | In the file of the connection |
| --- | --- |
| `device/descriptor.bin` | `Device.qml`: `types: "thermostat"` |
| `device/hall/descriptor.bin` | `Hall.qml`: `types: "hall"` |

With `types: ""` one of the two works with any firmware. Say nothing, and the program does not connect and tells you why.

## The device's side

The thermostat is two files, [`Device.hpp`](../examples/training_device/Device.hpp) and [`device.cpp`](../examples/training_device/device.cpp): its
data, its rules, and the names it serves them under. `Device.hpp` goes into a firmware as it is.
[How it is written](../examples/training_device/README.md).

## When something does not work

| You see | Do |
| --- | --- |
| "Telemetry UX 1.16 or newer was not found" | in the project of step 2 `cmake --preset here`: the preset names the folders. After moving them, write the new ones into `CMakeUserPresets.json` |
| "`Device.qml` says `pragma Singleton`, and Qt has to be told so too" | name the file in the line `telemetry_program(... CONNECTION ...)` and not in `QML_FILES` |
| a window with a file and a line | that is the mistake; the same is in the program's output |
| a panel that says "This panel was not told whose files to show" | write `files: Device.files` into it; the program's output has its file and line |
| a panel that says "This panel has no log" | write `log: Device.log` into it; the program's output has its file and line |
| a panel that says "This panel was not told what to show" | write `history: past` into it, where `past` is the `id` of your `TelemetryHistory`; the program's output has its file and line |
| "it has none of the values this program records" | compare the names in `paths` of `TelemetryRecorder` with those in the Device tree: `group/Name`, capitals count |
| "cannot open output file thermostat.exe: Permission denied" | close the program, then build |
| on Windows, a message that `Qt6Core.dll` was not found | the kit's `bin` is not on `PATH` in this terminal |
| "The types of the device are made from ... with Python 3.10 or newer" | install Python, or take the folder `device` out of the project: the program then works with any firmware |
| "Refused by this program" | [another firmware](#another-firmware-comes): the window says what changed |
| "the folder has letters other than plain Latin" | Qt's own tool does not find such a folder on Windows: choose another, a space is fine |

Further: [everything a program declares](QmlElements.md), [the panels](../lib/qml/Telemetry/UX/README.md),
[other starting points](ProjectStarter.md).
