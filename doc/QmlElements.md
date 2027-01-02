# A device's program in QML

Everything a program of one's own declares, in one place. **Frozen since 1.0.0:** what this page documents
is API; a member removed or changed needs a major version and a [MIGRATION](../MIGRATION.md#100-the-api-frozen-december-2026)
entry, and `tests/qml_recording` fails on a documented member that is gone, as it does on an undocumented one. To start from nothing, go
through [Your device in 15 minutes](YourDeviceIn15Minutes.md) first.

What says here that it **may still change** is not frozen yet: [what that means](../MIGRATION.md#what-may-still-change).

```qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    width: 900; height: 600; visible: true

    TelemetrySession { id: dev; host: "192.168.1.50"; autoConnect: true; allowChanges: true }
    TelemetryField { id: voltage; session: dev; path: "measure/Voltage" }
    TelemetryField { id: gain; session: dev; path: "device/Config.gain" }
    TelemetryCommand { id: reset; session: dev; path: "system/Reset" }

    ColumnLayout {
        anchors.fill: parent
        Label { text: voltage.available ? voltage.text + " " + voltage.unit : voltage.problem }
        Slider { from: gain.low ?? 0; to: gain.high ?? 1; value: gain.wanted ?? 0; enabled: gain.writable
                 live: false; onPressedChanged: if (!pressed && value !== gain.wanted) gain.write(value) }
        Button { text: "Reset"; enabled: reset.available && !reset.busy; onClicked: reset.press() }
        TelemetryPlot { session: dev; paths: ["measure/Voltage"]; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
```

| | |
| --- | --- |
| [`TelemetrySession`](#telemetrysession) | the connection |
| [`SerialLink`](#over-a-serial-port) | a device behind a serial port (`import Telemetry.Serial`) |
| [`TelemetryConnectionBar`](#telemetryconnectionbar) | the address or the serial port, the button, the state and why there is no device |
| [`TelemetryRefusal`](#telemetryrefusal) | what changed in a firmware that the program refuses, and Save |
| [`TelemetryChangesTable`](#telemetrychangestable) | that table by itself, for any two descriptions |
| [`TelemetryWindow`](#telemetrywindow) | a window in the panels' colours |
| [`TelemetryField`](#telemetryfield) | one value: read, shown, written |
| [`TelemetryCommand`, `TelemetryService`](#telemetrycommand-and-telemetryservice) | one call |
| [`TelemetryLogPanel`](#the-log-and-what-is-wrong-now) | what happened: the connection, every write and call, lines of the program's own |
| [`TelemetryProblem`, `TelemetryProblemsPanel`, `TelemetryProblemsButton`](#what-is-wrong-now) | what is wrong now, since when, and what mends it |
| [`TelemetryFilesPanel`, `TelemetryFilesTabs`](#the-devices-files), [`TelemetryFilesQuestion`](#a-copy-back-to-the-device) | the device's files: seen, opened, saved, written back; and the question before a write for a window without those panels |
| [`TelemetryPlot`](#telemetryplot) | values over time, from memory |
| [`TelemetryArray`, `TelemetryArrayPlot`](#telemetryarray-and-telemetryarrayplot) | samples of a signal, lines of a spectrum |
| [`TelemetryArrayPanel`](#telemetryarraypanel) | any array of the device as a picture, chosen by the person |
| [`TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPlot`](#recording) | values over weeks, in a file (`import Telemetry.Recording`) |

Every panel of [`Telemetry.UX`](../lib/qml/Telemetry/UX/README.md) comes with the same
import. Those that show the device's values and calls take `provider: dev.provider`: `EndpointTreePanel`,
`EndpointPanel`, `WatchlistPanel`, `BatchPanel` and `TracePlot`. The three under the panels of the device's files -
`DeviceFilesPanel`, `DeviceTransfersPanel`, `FileViewer` - take the models of [`dev.files`](#the-devices-files), or such as a program makes in
C++ ([Device files](../lib/qml/Telemetry/UX/README.md#device-files)). The Watchlist comes folded, showing only
its title; one that has the room to itself says so, so that its rows are shown:

```qml
WatchlistPanel { provider: dev.provider; collapsible: false; Layout.fillWidth: true; Layout.preferredHeight: 230 }
```

(`expanded: true` shows the rows and leaves the title to fold them again.)

## What holds for all of them

- **`session` and `path` say which.** The path is the one every panel shows and
  copies: `measure/Voltage`, `device/Config.gain`, `scope/Samples[3]`. Both may be bound.
- **Nothing is started by hand, and it ends with the element.** One destroyed by its
  `Loader`, `Repeater` or page is asked for no more; hidden alone, it is.
- **A value is asked for once**, at the shortest interval anyone wants, however many
  elements show it, and everyone hears every reading. What the panels' Watchlist reads
  at least as often is taken from there. Intervals are in milliseconds.
- **`available` and `problem`.** Where something cannot be had, `problem` says why in
  words that can be shown: no device, no such path, a Command where a value was named.
- **`status` is the same for a program**, which must not read words that are translated:

  | | |
  | --- | --- |
  | `Telemetry.Ok` | as it was asked: `available`, connected, recording |
  | `Telemetry.Idle` | nothing is asked: no session (also one that was destroyed), no path, not active, not open |
  | `Telemetry.Waiting` | asked and not there yet: connecting, the first reading, a file begun |
  | `Telemetry.NoDevice` | no device is connected |
  | `Telemetry.NoSuchPath` | this device has nothing of that kind at that path |
  | `Telemetry.NotAllowed` | the program does not change the device |
  | `Telemetry.Failed` | refused, by the device, the connection or the disk |

  How a write or a call ended is `writeOutcome` and `outcome`: `Telemetry.Done`, `Accepted`
  (a Command taken and not finished), `Refused` (not done: refused here, by the device, or
  never sent), `Unknown` (the reply was lost, or the device answered with an internal error: **it may have been done**), `None` meanwhile.
- **`allowChanges` of the session is the program's one gate** for writes, Commands and
  Services. Off, as it is by default, nothing here changes a device. A panel still
  asks the person for each connection. C++ of the program's own that writes or calls through
  `connection` goes past it, and asks `allowChanges()` first.
- **Nothing is refused silently and nothing is repeated by itself.** A write or a call
  that was not made says why (`writeOutcomeText`, `outcomeText`; a call made while another is
  still on its way says so, and `finished()` is not told for it), and returns `false`; a lost
  reply is said as that. Each is in [the session's log](#the-log-and-what-is-wrong-now) too, made or not.
- **A handler may do anything**: write, call, destroy the element or another one, move
  it to another path, end or destroy the session. All of a change is there before the
  first of its signals.
- **A session destroyed is a connection that ended for good**: `session` is null,
  nothing goes on saying it is available or recording, and what was read last stays,
  as it does while a device is away.

## TelemetrySession

| | |
| --- | --- |
| `host`, `port` | where the device answers, `127.0.0.1` and `5577`; a change is for the next `open()` |
| `link` | another way to the device, a `TelemetryLink`: [`SerialLink`](#over-a-serial-port). While one is set, `host` and `port` are not used |
| `open()`, `close()` | connect and disconnect. `open()` takes whatever device is there now, also after a connection that broke in the middle of a request. While a connection is being made already it is false, and `problem` says so; a try of `reconnect` at another place gives way to it |
| `autoConnect` | `open()` once at start |
| `reconnectInterval` | how long after a connection ended, or could not be made, it is made again; 0, the default: never. From `open()` until `close()`. A program nobody watches wants it. After a break in the middle of a request it goes on where that connection was: given another address meanwhile, it says so in `problem` and waits for `open()` |
| `reconnect` | which connections are made again by themselves. `TelemetrySession.ByInterval`, the default: as `reconnectInterval` says, and none without one. `TelemetrySession.WhileRecording`: one that broke off while a [`TelemetryRecorder`](#recording) of this session recorded, until the recording goes on; not one that nobody records. `TelemetrySession.Always`: every one, from `open()` on. Without a `reconnectInterval` these two pause 1, 2, 5 and 10 seconds before the next try and 10 from then on, so they ask some 20 seconds apart where nobody answers, for a try takes ten itself then; a device that comes and goes does not begin that anew, a connection that held for 10 seconds does. It is looked for only where it was: another `host`, `port` or `link` ends that of `WhileRecording`, and `Always` goes on with the new one. `close()` ends it, the end of the recording ends that of `WhileRecording`, a try under way too, and a connection that the program ended itself by `connection` (`disconnect()`, `close()`) is not made again by these two. No write, Command or Service is ever repeated. May still change |
| `lookingFor` | which device is looked for, and where: "Pump 3 on COM6", with [its sign](#what-it-is-called) where the name does not tell which one it is, or where alone when it has no name; "" unless a connection that broke off is being made again, at the same place. May still change |
| `connected`, `connecting`, `problem` | the state, and why there is no device. While `reconnectInterval` tries again the last reason stays, until there is a device or another reason |
| `trying` | there is no device and it is being looked for: an attempt runs, or `reconnectInterval` will make the next. It does not come and go with each attempt, as `connecting` does. May still change |
| `missing` | the paths that elements of this session name and this device does not have, or has as something else: a value, an array, a Command, a Service, a plot's curve, a recorded value. Empty while no device is connected. May still change |
| `deviceName` | the name the device says it has |
| `calledAll(devices)` | what each of `[{ id, name, keeps }]` is called now, for a list of the last devices for example; `id`, `name` and `keeps` are `connection.deviceId`, `deviceName` and `connection.keepsName`. A name that does not tell which one it is has its sign beside it. May still change |
| `shownName` | what it is called, for a title or a line: by itself where it keeps a name, else [as you called it](#what-it-is-called), else as its firmware says. `device.sign` is its ID for the eye where that name does not tell which one it is. Both may still change |
| `allowChanges` | whether this program may change a device at all; off by default. The elements and the panels ask it; C++ through `connection` has to ask it itself |
| `fieldInterval` | how often the fields are read that say no interval of their own: 500 |
| `log` | what happened and what is wrong, from the session's first moment: [the log](#the-log-and-what-is-wrong-now). **May still change** |
| `files` | the device's files: opened on this computer, saved where the program says: [the device's files](#the-devices-files). **May still change** |
| `watchPaths` | what the Watchlist holds once the first device is there; a group's path gives all its values |
| `arrayPaths` | the paths of the device's arrays of numbers, those inside a struct and the rows of a matrix too, in the Device tree's order; the first 1,024 of more. **May still change** |
| `types`, `refused`, `otherDevice`, `changes`, `device`, `descriptionFile`, `savable`, `saved`, `saveDescription()` | for a program that works with [only one firmware](#only-one-firmware) |
| `provider`, `newProvider()` | what the panels take; those of one provider share its selection, Watchlist, Plot and Batch |
| `connection` | the SDK's `ConnectionSession`, for everything else: files, the device's identity |

A program in C++ that has its connection already makes one over it, for the elements and panels that ask for a
session: `TelemetrySession session{connection, binding, *provider};`. It opens and closes nothing then; the program does,
its `allowChanges` is the binding's `setMutationsAllowed()`, and what it was given has to outlive it. A device that the program's
connection refuses is `refused` here too; a program that connects again by itself does not while that is so. Where the program
keeps a `TelemetryLog` of its own, `TelemetrySession session{connection, binding, *provider, log};` writes the elements' writes and
calls into that one; `log.follow(&connection)` and `log.follow(provider)` bring the rest. **This way may still change.**

### Which device it is

Three things say something of a device, and none of them stands for another:

| | It says | It does not say |
| --- | --- | --- |
| the description's fingerprint | whether data and firmware fit: the paths, the types | which device it is: two of one kind with one firmware have the same |
| the ID, in the device's identity file | which physical device it is | where it is connected, or what it can do |
| the port, the address | where it is connected | which device it is: boards change places on one COM6, and a router gives addresses anew |

Whatever is kept over a break belongs to one device: a value typed and not sent, polling, a run of a recording. It comes back to the device with the same ID.
For another ID nothing comes along, and the Log says once what was typed, and for whom. A device without an ID may be the same one or not: what was typed stands
beside its own values until a person puts it in, and polling waits for *Start*. A recording goes on in its run, for it does nothing to a device: each connection is
a session of its own in it. So give each device an ID of its own: the microcontroller's
own number does, `identity.set(telemetry::protocol::identity::hexId(uid, text), name, model, firmware)`. The same ID in every board, written into the firmware by hand, is
worse than none: they are one device to the program then, and what was typed for one stands in the next, one *Apply* from being written.

#### What it is called

Most boards have their name from the firmware, the same in each, and keep no other. Such a one is called as you called it on this computer: once, in the universal client (*Device › Rename the
device…*), and it is there in every program of yours, in the log and in all words of the panels; in one that is connected just then, from its next connection on. `Device.shownName` is that name for a title of your own. A device that keeps its name, for its firmware lets it be written and saves it,
is called by that one everywhere, and a name given here counts no more.

A name belongs to the ID. Without one there is none, it never says which device it is, and it does not leave this computer: the device's folder is called as the device calls itself, so that a project is the same for
your colleague. Where a name is the firmware's, or two devices have the same, `Device.device.sign` stands beside it: `1D003F0012…3333`, the first ten signs of the ID and the last four, or all of one that has sixteen or less.
In a list of devices, in "Looking for NUCLEO-H7S3L8 1D003F0012…3333 on COM6…", at a file that goes to one and at a recorded run it stands there too.

A name that holds a mark which turns the text after it round (U+202A to U+202E, U+2066 to U+2069) is not taken: the sign beside it would read backwards. Of a device's own name such a mark is left out where it is shown. Letters of a script that
goes from the right to the left need none of them: between such a name and the sign stands U+200E, or the sign's first digits would go to the other side of it. `DeviceNames::withSign()` joins the two so.

The names are in `Telemetry/device-names.json` where the system keeps settings (on Windows `%LOCALAPPDATA%`, on Linux `~/.config`), and nothing writes there but that press. `TELEMETRY_DEVICE_NAMES` in the environment is another file, for a check.
In C++ it is [`DeviceNames`](../lib/core/Telemetry/UX/DeviceNames.hpp).

In the library's own code there is one function for the question which one it is, `sameDevice()` in [`SameDevice.hpp`](../lib/core/Telemetry/UX/SameDevice.hpp). Whoever keeps something of a
device that can act on one asks it, and compares neither fingerprints nor addresses for that.
And one for what a device is called, `deviceHere()` in [`DeviceHere.hpp`](../lib/qt_connection/Telemetry/UX/DeviceHere.hpp) with `shown()` and `words()` of what it gives. Nobody takes the
name from a connection beside it; [`tests/support/one_name.py`](../tests/support/one_name.py) finds who does.

### Only one firmware

A project that has the device's description, `device/descriptor.bin`, makes a program that works with only the firmware it describes and
refuses any other ([how, and who wants it](YourDeviceIn15Minutes.md#any-firmware-or-only-one)). The session does it; the
[bar](#telemetryconnectionbar) or a [`TelemetryRefusal`](#telemetryrefusal) shows it. New in 1.6.0, and **all of it may still change.**

| | |
| --- | --- |
| `types` | which description this session is held to, by its name. The program's only one need not be said. With several each session says its own, or it does not connect; `""` is none: any firmware. For the next `open()` |
| `refused` | the last connection was to a device with another description. No value of it was read, nothing in it changed; `connected` stays false, `problem` says it in words. `reconnectInterval` does not try again. Until the next `open()` |
| `otherDevice` | it is another product, not another firmware |
| `changes` | what is otherwise in it, one of these for each, first what weighs most: `what` (`"added"`, `"gone"`, `"type"`, `"access"`, `"ask"`, `"unit"`, `"range"`, `"step"`, `"decimals"`, `"default"`, `"order"`, `"other"`), `path`, `was` and `is` in words, `standsBefore` (of a member of a struct that is new or gone: the one after it, "hold"), `answer` (a part of what a Service answers), `text`, all of it as a line, "room/Limit is in K now, was in °C", and [`weight`, `advice`](#telemetryrefusal) |
| `device` | who is connected, or was refused: `name`, `model`, `firmware`, `fingerprint`; of a refused one `builtFor` too, the fingerprint of the description in this program |
| `descriptionFile` | the project's file, its whole path, in a Debug build; `""` in any other. While a device is refused, of the description it was refused for, whatever `types` says by then |
| `savable`, `saved` | whether `saveDescription()` can put the refused device's description there; whether it is there already, and the program has to be closed and built again |
| `saveDescription()` | replaces that file and no other. `""` once it is done, else why not, and then nothing was changed |

While a device is refused every element says "This program refuses the device." in its `problem`, with the `status` `Telemetry.NoDevice`.

### Over a serial port

```qml
import Telemetry
import Telemetry.Serial

TelemetrySession {
    id: dev; autoConnect: true; reconnectInterval: 2000
    link: SerialLink { id: uart; portName: "COM6"; baudRate: 115200 }
}
ComboBox { model: uart.ports; onActivated: uart.portName = currentText }
```

For a port that may also be typed, `ChoiceField` of `Telemetry.UX` (it may still change) is a text field with a list:

```qml
ChoiceField {
    text: uart.portName
    choices: uart.ports.map((port, at) => ({ value: port, detail: uart.portDescriptions[at] })) // note: a word at the end of the row, noteName: what of it may be shortened
    onListOpening: uart.lookForPorts()
    onEditingFinished: uart.portName = text
    onPicked: port => uart.portName = port
}
```

An editable `ComboBox` completes what is typed from its list: COM1 becomes the COM10 that happens to be there. The list opens at the row of
what stands in the field, "com6" at COM6; `same: (one, other) => ...` says it where two texts are one value in another way.

| | |
| --- | --- |
| `portName` | `COM6`, `/dev/ttyACM0`; a change is for the next `open()` |
| `baudRate` | 115200 by default; 8 data bits, no parity, one stop bit, no flow control |
| `ports`, `refreshPorts()` | this computer's serial ports, those on USB first, then COM9 before COM10. `refreshPorts()` looks for them, and `ports` has them in the next line: it takes some 10 ms, and 0.1 s at most when a driver is slow; then they come later |
| `lookForPorts()`, `portsKnown` | the same without waiting at all, for a list on screen; false until the ports were found once. May still change |
| `likelyPort` | the only one on USB, which is likely the device; "" when there is none or more than one. May still change |
| `portDescriptions` | what each of `ports` is, in the same order: "STMicroelectronics STLink Virtual COM Port"; "" where the system says nothing. May still change |
| `label`, `problem` | "COM6 at 115,200 baud"; why it cannot be opened, "" when it can |

The device speaks the SDK's serial profile: COBS frames with a CRC, as the NUCLEO
example does. The session and its elements are the same over it as over TCP.
A port that cannot be opened is a connection that could not be made, said
in `problem` ("COM6 is in use by another program. Close it there, then connect again."); `reconnectInterval` tries it again.
The window goes on while a port opens, however long its driver takes.

`Telemetry.Serial` is a module of its own, in the package's `qml_serial` component
(`TELEMETRY_UX_BUILD_SERIAL`): a program without it links no Qt Serial Port.

The packages the [15-minute page](YourDeviceIn15Minutes.md) installs hold it. Built with git, by hand, it needs
`--recording-and-serial` and a checkout of [COBS](https://github.com/shpegun60/cobs),
which the SDK's serial transport is built from (it also builds `qml_recording`, below):

```sh
git clone https://github.com/shpegun60/cobs
python telemetry-ux/tools/install_packages.py --qt /path/to/Qt/6.12.0/kit --output C:/Telemetry --recording-and-serial --cobs-root cobs
```

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml_serial)
target_link_libraries(app PRIVATE TelemetryUX::qml_serial)
```

## TelemetryConnectionBar

```qml
TelemetryConnectionBar {
    session: dev
    links: [SerialLink {}]
    Layout.fillWidth: true
    Button { text: "Settings"; onClicked: settings.open() }
}
```

Where the device is, the button, how the connection stands and why there is no device: ready for the top of a window, from
280 pixels wide. Enter in a field connects. New in 1.5.0, and it may still change.

| | |
| --- | --- |
| `session` | the connection it shows and works |
| `links` | the ways beside the network, usually one [`SerialLink`](#over-a-serial-port): then a person chooses between the network and a serial port, by what the ports are, or types one. Without them there is the network alone; a session with a `link` of its own has that one named |
| | A session that begins on a serial port has the same link: `readonly property SerialLink serial: SerialLink { portName: "COM6" }` and `link: serial` in the session, `links: [dev.serial]` in the bar |
| `network` | whether the network is one of the ways where there are `links`: on. Off for a device that has only a serial port: one link alone is then shown without a choice |
| `category` | where its memory is among the program's settings: `"Connection"`. `""`: it remembers nothing |
| `content` | what is written inside it, after the state |

- **The only port on USB is put into the empty field**, for it is likely the device: once, and never over what a person or the
  program said. Nothing connects by it, and it is not remembered until a person has typed it, picked it or connected with it.
- **It remembers what a person chose**, and that wins over the address the program begins with, until the program itself names
  another one: change the `port` in the code, and the next start begins there. With `autoConnect` the session
  connects there at the next start. The settings are the program's own: `QCoreApplication::setOrganizationName()` and
  `setApplicationName()` in `main()` say whose.
- **A second device has a bar of its own, with a `category` of its own.** Two bars of two sessions under one name are a
  warning in the program's output, for each would open the other's device next time.
- **The last eight devices are a list under the address**, each as [it is called](#what-it-is-called) now, with where it was and when: one row for a device
  that has an ID, wherever it was, and one for an address. A row fills the fields and connects nothing. They are kept under `category`.
  Two boards of one kind have the signs of their IDs beside the name, "NUCLEO-H7S3L8 1D003F0012…3333". For a list of a program's own `Device.calledAll([{ id, name, keeps }])` says the same of each.
- **The list of the ports says who was there last**: "Pump 3 was here, 14:20", or the day. Never that it is there: which board is at a port nobody knows before a connection. Nothing is said of a port where the last one had no ID, or was
  refused. A long name is shortened in its middle where there is no room; "was here", when, and the sign of an ID never are, and the whole of it is there on hover.
- **"192.168.1.10:5577" fills both fields**, pasted at once, typed when the field is left or with Enter. An IPv6 address has brackets then: "[fe80::1]:5577".
- **A slow device says how far it is**: "Connecting… 40 %", once its description has taken a second.
- **What a serial line lost and was asked for again** is said on hover of the state: "3 answers were lost on the line and asked for again, the last at 14:20". One in an hour is nothing; several in a minute are a cable that is too long, or a baud rate too high for it.
- **The reason stands still** while the session tries again, and the button is *Cancel* all that time; after a break it says "Looking for
  Pump 3 on COM6…", with *Stop looking*.
- **What the program names and this device does not have** stands under the word that it is connected: "This device has no
  room/Limit" ([`missing`](#telemetrysession)).

- **A firmware the program does not work with** is refused: "Refused by this program", and a [`TelemetryRefusal`](#telemetryrefusal) under it.

## TelemetryRefusal

```qml
TelemetryRefusal { session: dev; Layout.fillWidth: true }
```

What stands in the window when the session [refuses a firmware](#only-one-firmware): the reason, a table of what changed with what each change asks
of you, *Save the new description* with the file it replaces, and after it what to do next. There while something is refused, and
otherwise not at all. A `TelemetryConnectionBar` has one inside, so this is for a program without the bar. From 280 pixels wide; many changes scroll,
and *Save* stays in sight. New in 1.6.0, and it may still change.

| | |
| --- | --- |
| `session` | the connection it tells of |

- **The weight of a change** is in its colour and its place. First stands what breaks the code (`weight` is `"breaks"`: gone, another type, another
  access), then what builds as before and means something else (`"misleads"`: a unit, a range, members of a struct in other places: "Ki 2nd, Kd 3rd" and "Ki 3rd, Kd 2nd", or a new one before them; or a Command that a person is to be [asked](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/Commands.md#ask-before-it-runs) about now); both in the warning
  colour. The rest (`"minor"`: a default, a step, how many decimals are shown, the order of the device's own values, something new that moves nothing) has the ordinary one. `advice` is what to do, in words that are true of the next build; it is `""` of a kind of change that came with an SDK after this library. The order, the
  weight and the words are decided in one place, `descriptionRows()` of `<Telemetry/DescriptionRows.hpp>`, which a window of your own over two
  descriptions calls too. The table is [`TelemetryChangesTable`](#telemetrychangestable).
- **Save is there in a Debug build**, which knows its project. A program that was given away shows what changed and says that it takes a newer version of
  the program or the firmware it was built for.
- **Another product is called so.** Nothing of it is shown or saved.
- **A window of your own instead** takes `refused`, `changes` and the others of the session:

  ```qml
  Label { visible: dev.refused; text: [dev.problem, ...dev.changes.map(change => change.text)].join("\n") }
  ```

## TelemetryChangesTable

```qml
TelemetryChangesTable { changes: dev.changes; Layout.fillWidth: true }
```

What changed between two descriptions of a device: the value, what is otherwise, what it was, what it is now, and what to do. The refusal above
has it inside; a window of your own shows with it what a new firmware changed for a program that was built for the old one. New in 1.8.0, and it
may still change.

| | |
| --- | --- |
| `changes` | the rows: `changes` of a session, or in C++ `descriptionRows(integration::qt::descriptionChanges(old, now))` |
| `advising` | whether what to do stands with each: `false` where nobody builds the program |
| `font` | of its words |

- **A member of a struct that is new or gone says before which it stands:** "f32, before hold". C++ that writes the struct in braces, `{1, 2, 3}`,
  still compiles with one more, and every number from there on goes into another member; so the row warns and says what to do: "add a number for it before that
  of "hold"". As many new as gone in one place move nothing, and it does not warn. Where a struct in the struct is written without braces of its own, a member at the end of the inner one moves the others
  too, and that it does not say.
- It is as high as its rows, up to about eight; more scroll, with the wheel, or with Up and Down once the table has the keys.
- Where it is narrow, what to do stands under each change, and then the two values as well.

## TelemetryWindow

An `ApplicationWindow` whose palette is the panels': the controls beside them take it. The panels
take the Theme's colours in any window, this one or a plain `ApplicationWindow` (they derive from
`ThemedPane`; `TracePlot` writes the same roles and paints the same ground itself, its first child, `plotGround`); the
window's palette is for what stands beside them.
Select the style before the engine is made, and load the window; both are in `<Telemetry/Program.hpp>`, new in 1.5.0, and may
still change:

```cpp
telemetry::ux::useTelemetryStyle();
QQmlApplicationEngine engine;
return telemetry::ux::showWindow(engine, "Thermostat", "Main") ? application.exec() : 1;
```

`showWindow()` loads `Main.qml` of the program's module and shows it. When it cannot be made, a window says in which file and
line and why, as the program's output does, and the program ends with 1 once that window is closed. Without this header:
`QQuickStyle::setStyle("TelemetryDark")`, `QQuickStyle::setFallbackStyle("Basic")` and the engine's own `loadFromModule()`.

In `CMakeLists.txt` one line does the rest, after `qt_add_qml_module()`:

```cmake
telemetry_program(thermostat CONNECTION Device.qml)
```

`CONNECTION` names the files with `pragma Singleton` that hold a `TelemetrySession`, one for each device; Qt has to be told that
they are singletons, and this does it. The device's description in the project, `device/descriptor.bin`, is optional: with it the program works with
[only that firmware](#only-one-firmware). In a Debug build QML can be debugged and previewed; in any other a program on Windows has
no console window beside its own. New in 1.5.0, and it may still change.

## TelemetryField

```qml
TelemetryField { id: gain; session: dev; path: "device/Config.gain"; interval: 200 }
```

| | |
| --- | --- |
| `interval` | 0, the default: the session's `fieldInterval` |
| `text` | the value in words, for a label: a number with [as many decimals as the device says](#how-many-decimals), or with every digit where it says nothing; `true`, an enum's name |
| `value` | as a number, a bool or an enum's code; undefined before the first reading, and for an integer past what a number holds exactly |
| `unit`, `low`, `high`, `outOfRange` | what the device declares, and whether the reading is past it |
| `write(value)` | a number, a bool, an enum's name or a text, then read back; `true` when it was sent (or is waiting its turn), `false` when it was refused, with the words in `writeOutcomeText`. Of several to one path only the newest waits |
| `wanted` | what a control shows: what was last asked until the device has it, the device's value otherwise |
| `writable`, `writing`, `writeOutcomeText` | whether it can be written, whether a write is on its way or not read back yet, and the words for why the last was not made or not known (beside `writeOutcome`) |

**Bind a label to `text` and a control to `wanted`.** The label says what the device
holds. The slider stays where it was put until the device has it, and goes back when
the device does not take it; bound to `value`, every reading would pull it back.

**A slider writes when it is let go:** `live: false` and `onPressedChanged: if (!pressed && value !== gain.wanted) gain.write(value)`, as above. With
`onMoved` alone the device gets every place on the way, and a motor goes there. A key writes each step either way. A number beside it that goes along
while it is pulled: [`Main.qml`](../examples/qt_device/Main.qml) of the new project.

## TelemetryCommand and TelemetryService

```qml
TelemetryCommand { id: start; session: dev; path: "control/Start" }
Button { onClicked: start.press({ rate: 1.5, mode: "Run", times: 2 }) }

TelemetryService { id: scale; session: dev; path: "control/Scale" }
Button { onClicked: scale.press({ value: 2, factor: 3 }) }
Label { text: scale.response?.result ?? "–" }
```

**`press()` is for a button, `execute()` and `call()` are for what a program sends by itself**, from a `Timer` or one after another.

| | |
| --- | --- |
| `execute(request)`, `call(request)` | the request by its members' names, every one of them; nothing for a call that takes none. What does not fit is refused before anything is sent. They return `true` when the call was made and `false` when it was not (refused, or another call still on its way), with the words in `outcomeText` |
| `busy` | one is on its way. Another meanwhile is not made, nor kept |
| `outcome` | how the last one ended: `Telemetry.Done`, `Accepted`, `Refused`, `Unknown` |
| `outcomeText` | why it was refused or is not known; empty when it was done |
| `finished()` | once for every call, when it has ended. Another path or session drops a call on its way: the device may still run it, and its end is not told |
| `response` (a Service's) | the last answer by its members' names; an enum is its name, an integer past what a number holds exactly its text |
| `press(request)` | for a button: asks first, as the library's panels do, where there is something to ask, and sends at *Run*. Below |
| `askText` | what the device wants a person asked before this runs, in its own words; `""` when it wants nobody asked |

**`execute()` and `call()` ask nobody:** what a program sends is sent, also once more after a reply that was lost (`outcome` is `Telemetry.Unknown` then: the device may have
run it). **`press()` asks**, with the library's own dialog, [the question of its panels](#a-question-before-a-command): when the device wants a person asked about this one, and
when it may have run already.

```qml
TelemetryCommand { id: reset; session: dev; path: "pump/Reset" }
Button { text: "Reset"; enabled: reset.available && !reset.busy; onClicked: reset.press() }
```

- It is asked in the window that has the keys, or else in the one that the element stands in; where the program shows none, `press()` is `false` and `outcomeText` says so.
- It returns `true` when the call was made or a person is being asked. At *Cancel* nothing was called, and `finished()` does not come.
- What would be refused is refused with nobody asked.
- **After *Run* exactly that goes which was asked about, or nothing.** With another `path` or `session`, without the device, or with changes locked, the question goes at once: `outcome` is `Telemetry.Refused`, `outcomeText` says
  why, "Not run: the connection was lost while it was asked about.", and `finished()` comes.
- With a dialog of your own: `onClicked: reset.askText ? sure.open() : reset.execute()`, and `reset.askText` is its text. It is yours then to close it when `available` goes, for another device may be there by the time it is answered.

`press()` and `askText` are new after 1.17.0 and may still change.

## The log, and what is wrong now

```qml
TelemetryLogPanel { log: dev.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
```

**All of it may still change**, new in 1.7.0.

A session keeps a log by itself: the connection, every write and every call of its elements and of its panels, and what is
wrong now. The panel shows it. It says its name and folds to one line, the newest event, or an error that nobody has looked at
yet; `folded: true` begins so. On a page or a tab that says "Log" already write `title: ""`.

The filter wants every word you type, in any order: `refused 28`. A time as it stands on the screen works too: `13:12`. Ctrl+F
goes there from the whole window while there is one log in it. The panel fits from 280 pixels wide.

| Of `TelemetryLogPanel` | |
| --- | --- |
| `log` | the session's, or a `TelemetryLog` of the program's own. A panel without one says so in its place, and in the program's output with file and line |
| `title`, `folded` | its name, "Log", which is also the name of the file that *Save* offers; and whether it is one line |
| `filterText`, `minimumSeverity` | what is looked for, and how bad an event is at least: `Telemetry.Warning`. The person may change both |
| `reveal(number)` | shows an event, open and in the middle; a filter in the way is put aside and offered back. `false` when it has left |
| `takesUndoKey` | Ctrl+Z in the list brings back what *Clear* took away. `false` in a window whose own Undo has that key: the menu does not promise it then |
| `focusList()`, `focusFilter()`, `save()` | what the keys and the pictures do |

**Lines of your own**, in QML, in a script beside it, and in C++ from any thread:

```qml
Button { text: "Note"; onClicked: dev.log.add("The pump was refilled by hand") }
```

```cpp
session->log()->error("The pump runs dry", "Pump");
```

`add`, `warning` and `error` say how bad it is. The second text says where from; without it, "Program". Of a text of several lines the
first is the event and the others are its list.

**What is in it by itself**, and how it is said:

| Event | Line |
| --- | --- |
| a connection | "Connecting to 192.168.1.50:5577…", "Connected to Thermostat", "Disconnected". One that is lost is an error with its reason; while the session tries again that is one line, not one for each attempt. When it is back within ten minutes of the last time and breaks off again, all of that is one line: "The connection broke off 10 times since 22:14:03, the last at 22:31:40. It is back after 0.5 s." |
| a write | "room/Limit = 22  written"; several of one value, less than ten seconds apart, are one line: "written 37 times, last at 14:18:58" |
| a call | "system/Restart  executed", "system/Average (2, 3) → 6  called · 19 ms" |
| a run of the Batch | one line for all of it: "Batch  5 of 6 done · 1 refused"; opened, it lists each item with what became of it: "room/Limit = 24  written". A run that only reads writes none |
| what takes longer than a second | "executing…"; its end takes the place of that line: "executed · 2.6 s" |
| a refusal | an error with a line of its own: "refused · the device does not take this value · it holds 22", or "not sent · room/Fan is read-only" |
| what ran and failed there | an error: "system/Restart  failed on the device" |
| what may have been done | a warning: "not confirmed · the reply was lost; it may have been written", and the same where the device answers with an internal error: it says so also when the Command has run |

Reading writes nothing, and neither does a write asked while no device is connected: the log says that already. What C++ asks through
`connection` is its own to say.

It is in memory, the last 2,000 events, and ends with the program. **A program that wants a file** writes one from `added`, or saves the whole:

```qml
Connections { target: dev.log; function onAdded(line) { if (line.severity === Telemetry.Error) alarm.play() } }
Component.onDestruction: dev.log.lines.saveTo("C:/logs/today.txt")   // "" when it is written, else why not
```

| Of `TelemetryLog` | |
| --- | --- |
| `add(text, source)`, `warning(text, source)`, `error(text, source)` | a line of the program's own |
| `added(line)` | once for every event, an operation when it has ended. `line.line` is all of it; `text`, `path`, `values`, `source`, `severity`, `time`, `timeText`, `detail` (its list, one a line) and `number` are its parts |
| `lines` | the events as a model, the newest first, with those names as roles: for a `ListView` of one's own, `count`, `errorCount`, `clear()`, `undoClear()`, `text()`, `saveTo(file)`. `LogFilterModel { log: dev.log.lines; text: "room" }` is what the panel filters with |
| `problems` | what is wrong now, as a model: `count`, `errorCount`, `warningCount` |

A program without a device declares one of its own, `TelemetryLog { id: log }`. Two devices have two logs, each with its session's; a `title`
tells them apart.

### What is wrong now

A button with the count, beside the state of the connection. A press shows the list, and what can be done about each stands on its line:

```qml
TelemetryConnectionBar { session: dev; Layout.fillWidth: true; TelemetryProblemsButton { log: dev.log } }
```

The connection that is lost, paths that the device does not have, watched values out of their range and [changes without an answer](#a-change-without-an-answer) are there by
themselves. One of your own is
there while `when` is true, says since when, and leaves two seconds after:

```qml
TelemetryProblem {
    log: dev.log
    severity: Telemetry.Error; source: "Room"
    when: room.value > 28
    text: "Too hot: " + room.text + " " + room.unit
    fixText: "Lower the limit"          // a link on its line; leave these two out if nothing can be done
    onFix: limit.write(20)              // runs when it is pressed, not before
}
```

| Of `TelemetryProblem` | |
| --- | --- |
| `log`, `when`, `text` | whose it is, whether it is wrong now, and the words, which may change while it lasts |
| `severity`, `source` | `Telemetry.Warning` or `Telemetry.Error`; where from |
| `fixText`, `fix()` | the words of the link that mends it, and its press: `onFix`. One without the other is said in the program's output |
| `goTo()` | *Go to* was pressed: `onGoTo: pages.currentIndex = 0`. Without a handler there is no such link |
| `hold` | how long `when` has to be false before it leaves, 2000 ms: a value at its limit would begin and end many times a second |
| `key` | its name, for a window that asks which one it is |

With room for the list itself: `TelemetryProblemsPanel { log: dev.log; Layout.fillWidth: true }`. It is as high as what is in it.

| Of `TelemetryProblemsPanel` and `TelemetryProblemsButton` | |
| --- | --- |
| `log` | as the log's panel |
| `title`, `folded` | of the panel: "Problems", and whether it is one line, the first of them |
| `goTo(key)` | where a problem leads that has no place of its own: `onGoTo: key => history.reveal(dev.log.problems.lineOf(key))` opens its line in a log panel `history` |
| `fixFor`, `fix(key)` | the window's words for a link over the library's, `fixFor: key => key === "session.connection" ? "Reconnect" : ""`, and its press |
| `focusList()` | of the panel: the keys go into it |
| `opensList` | of the button: `false` where the program has a panel for it, with `onClicked: pages.currentIndex = 1` |
| `quiet` | of the button: both counts always and no fill, for a status bar |

#### How many decimals

New after 1.17.0, and it may still change.

A firmware may say how many digits after the point are enough for a person, `.decimals(1)`
([how](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/ValueLimits.md#how-many-decimals-to-show)). The rows of the Watchlist and of the Device tree, Details, the
Batch, the chips of the Plot, its *Measure* and `TelemetryField.text` then show 230.1 where 230.1234 stood, and 12.0 for 12.

- **It is for the eye alone.** The whole number stands in the tooltip. An editor opens with it, *Copy* copies it, and what is sent, compared with a limit, recorded or exported is whole.
  `TelemetryField.value` is whole too: a program that takes its number out of `text` takes it from `value` now.
- **A value is shown whole where it would read on the other side of a limit:** 250.04 V of at most 250 is marked, and would read 250.0; 249.97 of at most 249.98 is not, and would read 250.0 too. So is one that the device
  read back otherwise than it was written.
- **What a person puts together is shown as it was typed:** the arguments of a Command, the request of a Service, a write in the Batch, and a value in Details until it is applied.
- A number format that a person chose, *Dec* or *Hex*, comes first. *Original* chosen for one row shows all of its digits.
- **A difference in the Plot has one digit more,** and a mean too, so two readings that look the same are still seen to be 0.04 apart. Its axis keeps steps of its own.
- *Min* and *Max* beside a value are shown as the value is, and *Mean* with one digit more; the tooltip has the rest. A recording does not know the decimals: History shows whole numbers.

#### A question before a Command

New after 1.17.0, and it may still change.

A firmware may say of a Command or a Service that a person is to be asked first, `.ask("All settings go back to the factory's.")`
([how](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/Commands.md#ask-before-it-runs)). *Details* then asks before it sends it, by the button and by
Ctrl+Enter alike:

> **Run Reset on Pump 3?**
> All settings go back to the factory's.

The Batch asks once, before it starts and never in the middle, about each Command in it that asks, the first five of many by name; *Execute from* asks about those from that item on:

> **Run the Batch on Pump 3?**
> The device wants these confirmed first:
> pump/Reset: All settings go back to the factory's.
> pump/Trip

- **It is no lock.** It guards against a slip of the hand in a window. The device carries out what comes, and what a program sends itself, `reset.execute()`, is sent: it is the
  program's to ask, and [`reset.press()`](#telemetrycommand-and-telemetryservice) asks for it.
- The device is called as it is now, and where its name does not tell which of two boards it is, its sign stands beside it. Of two Commands with one name the whole path is there.
- *Cancel* has the keys, and Esc is *Cancel*. For as long as a double click takes, the question takes no press and no key: it opens under the pointer, and nobody has read it yet.
- **What goes out after *Run* is exactly what was asked about, on the device that was named, or nothing.** Where something else would go by then, the question goes and the panel's line says why: "Not run: the Batch changed while it
  was asked about." So it is when the connection is lost, when changes are locked, when another Command is picked or other values are set, and when the panel shows another device of your program's: two boards without an ID are two, though
  their names are one. *Execute from* begins with the item that was pressed, wherever it stands by then.

#### A change without an answer

New in 1.12.0, and it may still change.

A cable is pulled while a write is on its way. Whether the device has it, nobody can say, and it is not sent again. So it stands there:

> Pump 3 (COM6), 14:32: room/Limit = 24, the reply was lost; it may have been written

- **A write** leaves by itself when that device is back and its value was read again, which the session does once. The Log then says what it is, and not whose write that
  was: "Pump 3 (COM6): room/Limit is 24 now; 24 was sent at 14:32 and had no reply". That device is the one with the same [ID](#which-device-it-is); one that says none
  may be another, and there the line stands until a person puts it away, or sends the same again from a panel and it is answered. So it is where the connection was gone before the
  device had said its ID: the line has the address and says so, and an address is no device.
- **A Command, a Service and the items of a Batch** no reading can tell of. They stand until *Put away* is pressed, or the same is sent to that device again. *Details* and the
  Batch ask before they do that: "system/Restart was sent to Pump 3 (COM6) at 14:32 and had no reply: it may have run already." It is the same question as [the one before a
  Command](#a-question-before-a-command), with both reasons where there are two. For a Batch the question names every
  one in it, the first five of many. On another device they do not ask; on one without an ID they do, once. They ask as well after an answer that leaves it open, an internal error;
  that is not in Problems, for the device did answer.
- **What a program sends itself**, `restart.execute()`, is sent: it is the program's to ask, or `restart.press()` does. `restart.outcome` is `Telemetry.Unknown` until the next call.
- A read that was lost is not there, and neither is a call that was given up because its element went, or one that the device did answer, with an internal error: its line in the Log has that.

They are in memory, as the log is, and end with the program.

In C++ the same is `session->log()->problems()->raise("pump.dry", telemetry::ux::Severity::Error, "Pump", "The pump runs dry")`, and
`resolve("pump.dry")` when it is over. A program that has its connection and provider in C++ makes a `TelemetryLog` and gives them to `follow()`.
One without a window at all has `LogModel` and `ProblemsModel` with `TelemetryUX::core`, and `SessionProblems` with `TelemetryUX::reading`
([the layers](Layers.md)).

## The device's files

```qml
RowLayout {
    spacing: 0
    TelemetryFilesPanel { files: dev.files }
    TelemetryFilesTabs { files: dev.files }
}
```

The first is the list, with *Download…* and what is downloaded under it. The second has a tab for each file that is opened by a double click. Neither
needs a width or a height. **All of it may still change**, new in 1.11.0.

- **In a row too narrow for both** the list is the first of the tabs, with all that was chosen and folded in it, and comes back by itself when there is
  room: from the list's width and 24 times the height of the letters on, 654 px as a rule. `Layout.preferredWidth` of the list is its share. So in a small window
  `TelemetryFilesTabs { files: dev.files }` alone has everything, and `TelemetryFilesPanel` alone only saves files.
- **Nothing here changes the device** unless the session has `allowChanges: true`: then an open file has [*Edit* and *Save*](#a-copy-changed-in-its-tab) and *Write to the device…*, and [each write asks](#a-copy-back-to-the-device). Nothing is asked of
  the device before one of the panels is to be seen.
- **The device's file never takes the place of a copy that was changed.** It opens beside it: `settings.json` *your copy*, `settings.json` *device, 14:20*. A line over
  the device's file says what is another, by its values in JSON and in a table, and has the ways on, *Open your copy* and *Replace your copy…*. That file is looked at and not
  changed: it is the copy that is edited, written to the device and given to another program.
- **What would be lost is asked first**, by one of the panels: replacing that copy, and files that are there already where several are saved. *Cancel* has the keys.
  Of two windows with these panels the one asks in which it was pressed.
- **The tabs on another page, or in another window:** a double click opens the file there, and nobody sees it. Bring them to the front yourself:
  `Connections { target: dev.files; function onOpening() { pages.currentIndex = 1 } }`.
- A copy that another program changes while its tab is open is read again when the window has the keys. With edits not saved it is left, and a line says so.
- What was saved, and what could not be read, is in the [log](#the-log-and-what-is-wrong-now), and a failure is a problem with *Try again*.

| Of `TelemetryFilesPanel` | |
| --- | --- |
| `files` | a session's `files` |
| `title` | "Files". One above the other with something else, the name folds the list to one line: what is downloaded, or went wrong last |
| `folded` | begins as that line |

| Of `TelemetryFilesTabs` | |
| --- | --- |
| `files` | a session's `files` |
| `current` | the [`FileViewer`](../lib/qml/Telemetry/UX/README.md#device-files) in front; `null` while there is none |
| `endpointRequested(path, place)` | a row of the descriptor, of the values or of a map leads to its endpoint. The rows offer it only where it is heard |
| `writeRequested()` | *Write to the device…* in the menu of a tab, only where it is heard, and not on the device's own file beside a copy. The program does it |
| `programRequested(file)` | *Your own Qt program…* over a descriptor and in the menu of its tab, only where it is heard |
| `listShown`, `toolsShown`, `takesTabKeys`, `questionsShown` | `false` in a window that has the list, a toolbar for a file, Ctrl+Tab, or the questions (`asked`, and those before it closes) of its own. By themselves they are right |
| `takesUndoKey` | Ctrl+Z in a file that was changed here. `false` in a window whose own Undo, an `UndoRouter`, has that key |
| `mayClose(then)` | for a program that ends in a way of its own, below |
| `writeBlocked` | why the file in front is not to be written now: *Write to the device…* is grey while it says something |
| `show(file)`, `close(files)`, `step(by)` | for keys and menus of your own: a file of this computer to the front, and the keys into it; the tabs of these files closed, what is not saved in them asked about first; the next tab, or by `-1` the one before |
| `viewers()`, `viewerOf(file)` | the `FileViewer`s in the order of their tabs, and the one of a file; `null` where it is not open |

| Keys | |
| --- | --- |
| Enter, Ctrl+S | open, or download, what is chosen in the list; Shift and the arrows choose several |
| F6 | from the list to the open file, and back |
| Ctrl+Tab, Ctrl+W, Ctrl+Shift+W | the next file; close this one; close all. In the list beside the tabs Ctrl+W does nothing: one more than there are files would close your window |
| Ctrl+R, Ctrl+S | read the open file again, download it. While a copy is edited, or has edits, Ctrl+S saves those |
| Ctrl+Shift+S | save what is shown, where that is another thing: the copy was changed, or the device is away |
| Ctrl+Z, Ctrl+Y | the last step in the bytes of a copy back, and again |

### The files without a panel

```qml
Button { text: "Save the events"; onClicked: dev.files.download("/logs/events.csv", "D:/bench/today.csv") }
Label { text: dev.files.problem }        // "No device is connected."
```

As long as nothing of it is used, nothing is asked of the device and no folder is made.

| Of `TelemetryFiles` | |
| --- | --- |
| `download(path, file)` | saves a file of the device as `file`, a whole path or a file dialog's URL. What is there is replaced |
| `downloadInto(paths, folder)` | several, with the device's own folders in it. Those that are there already are asked about |
| `open(path)`, `openBeside(path)`, `replaceCopy(path)` | reads a file into its copy on this computer, and shows it from there in `opened`; beside the copy; in its place |
| `available`, `problem` | there are files to be had; why not, why their list could not be read, or why the last call did nothing |
| `finished(path, problem)` | how one ended that was begun; `problem` is empty when it went well. The [log](#the-log-and-what-is-wrong-now) says it too, and a failure is a problem with *Try again* |
| `folder` | where the copies are kept, each device's in a folder with its name and its id: `devices` in the program's own data folder until another is said. `""` keeps none, and then no file is opened |
| `folderWanted()` | a file is to be opened while `folder` is `""`: name one, and it is opened then, or call `cancelAwaiting()`. Heard by nobody, `open()` is `false` |
| `awaiting`, `cancelAwaiting()` | the files that are opened once the device has said who it is; not after all |
| `connectionNumber` | which connection this is; 0 while there are no files to be had. A program that asks for a place compares it, for the next device may have a file of the same path |
| `saveFolder` | where the panels' windows for a place to save begin: the documents, then where the last file went |
| `list`, `transfers`, `opened` | the models, for `DeviceFilesPanel`, `DeviceTransfersPanel` and a `FileViewer` for each open file |
| `opening(path, file, view, beside)` | a file is in `opened` and is being read: bring it to the front |
| `question`, `asked(question)`, `answer(number, how)` | what has to be answered first, below |
| `write(path)`, `whyNotWrite(path)`, `writes` | asks, and writes the copy of a file to the device; why that is not to be had now, a few words, "" where it is; whether the session allows changes at all |
| `writeBlocked` | why this program does not write just now, in a few words of its own: `Binding { target: dev.files; property: "writeBlocked"; value: pump.value === false ? "" : "the pump is running, or it is not known" }`, beside the `TelemetryField` that is its `pump`: in another file that name is none, and then nothing is held back. It holds until the first byte has left, also after an answer |
| `device` | who is connected, as a question names it: "Pump 3", and "Pump 3, ID L-0002" where there is another one of that name |
| `writing` | the files that are on their way to the device now, or wait their turn, by their paths |
| `refused(why, copy)` | a way on that was pressed among the problems, or in a list of transfers, or `write(path)` of a button of your own, came to nothing: a sentence, and the place of the copy it was about, where that is known. The tabs say it, and the log of the session; a program that has neither on show says it itself |
| `writeAgain(id)`, `writingChanged()` | one that did not end well, by its row in `transfers`, once more: asked about like the first; when to ask `whyNotWrite()` again |
| `factsOf(file)`, `copiesChanged()` | what an open file is beside the others: whether it is the connected device's (`here`), the device's own beside a copy (`beside`, with `path`, `name`, `copy`, `latest` where it is no earlier version, and `changed`, how many bytes of that were changed), or shown from before what is on the disk now (`outside`), for it has edits, or some that were taken back; `downloaded`, where the device's file was saved over it. `yours`, for what a person wrote to a device that has another one now |
| `used` | the list, or a file, was asked for already, so the device is asked at every connection |
| `difference(file)` | what is another in the copy than in the device's file beside it, by its values: `what`, `device`, `yours`, and how many `more`. Of JSON and tables up to 1 MiB |
| `called(path)` | what a sentence of your own calls a file of the device: "plan.csv", or "/cfg/plan.csv" where the device has another of that name. Every sentence here has it so, and so has `question.name`, which is no name of a file on this computer then: `question.path` has that in its last part |
| `deviceFolder()`, `amongCopies(file)`, `deviceLabel` | the connected device's folder; whether a file is one of the copies; the folder's name for a device without an ID: where it is connected, "COM6". That is [no device](#which-device-it-is), so the line beside a changed copy says that it may be another's, and when it was read; `factsOf(file).unsure` is that sentence for a window of your own |
| `versionKept(path, file)` | what was read of the device before was another one, or somebody changed it since, or a copy had been written to the device, which has another one now: it is kept as `file` |
| `otherFirmware(facts)` | the copied descriptor is of another firmware; it was kept |

**A copy that somebody changed is never read over by itself.** `open()` shows the device's file beside it, from `device versions/latest` in the device's folder,
and an earlier version that was another one is kept there under the time it was read. A copy that was changed and written to the device goes to `your versions` once the device has
another one, for some devices forget it at their restart; its tab says *yours*. `replaceCopy()`, and a `downloadInto()` over files that are there, wait for
an answer. The two panels ask for it. In a program without them nobody does until it handles `asked`: the call is `false`, and `problem` says so.

```qml
Connections {
    target: dev.files
    function onAsked(question) { ask.number = question.number; ask.open() }      // question.what is "copy" or "files"
}
Dialog {
    id: ask
    property int number: 0
    title: "Replace what is there?"
    standardButtons: Dialog.Yes | Dialog.Cancel
    onAccepted: dev.files.answer(number, TelemetryFiles.Replace)
    onRejected: dev.files.answer(number, TelemetryFiles.Cancel)
}
```

The answer holds for what it was asked about: where that was changed meanwhile it is asked anew, and when the connection ends the question goes with it. It holds
minutes later too: a file that is another by the time the device's has been read stays, and the row says so. A copy is known again by its bytes, a file in a folder
of yours by its size and its time.

### A copy changed in its tab

With `allowChanges: true` there are *Edit* and *Save* between *Download* and *Write to the device…*; where the line is too short they are in the `⋯` menu, with *Discard the changes…*, *Restore the device's version…* and
*Undo*. *Edit* shows the bytes, and what is typed goes over them: the length stays, for a device cannot change the length of a file. *Save* is for the copy on this computer, and the device has what it had until it is written. The
list has a column for what the device allows, `rws`: read, written, and kept over a restart. What is kept of earlier files is only looked at.

**A window asks before it closes** over edits that are not saved, *Save*, *Discard* or *Cancel*, and when the program would end while a copy is on its way to the device: *Wait for it to end*, and it closes by itself then, or
*Close now*, or *Cancel*. If that write does not end well the window stays and says why. The two panels do it without a line of yours, for the cross of the window and for `Qt.quit()`, and before your own `onClosing`, which runs once,
when the window really closes. What a panel has shown once is asked about as long as its session is there, also when the panel shows another one's files by then, or its page is gone. One of several windows is asked about its edits only where no other one shows them, and a write goes on in those that stay. `Qt.exit()` asks nobody. For that, and for a program that goes on to
something else in the same window, there is `mayClose()`:

```qml
Button { text: "Leave"; onClicked: if (tabs.mayClose(() => Qt.exit(3))) Qt.exit(3) }
```

It is `true` where nothing is lost. Else it asks, and calls the function once it may be.

### What is kept of before

*Earlier versions…* in the `⋯` menu and in the menu of a tab lists what is kept of a file: as the device had it, before a write or when it was read again and was another one; as you wrote it, where the device has forgotten that; and as your copy was. One that is chosen opens in a tab of its own, with what is another in your copy.
**Make it your copy** puts it in the place of the copy: as an edit that is not saved, which *Undo* takes back. Nothing goes to the device by it; *Write to the device…* asks as ever. It has to be as long as the copy. What your copy was until then is kept too, where the device never had it, and *Save* waits until it is there. When a file that is read again takes the place of what you had written there, a line says so, and leads to it.

| Of `TelemetryFiles` | |
| --- | --- |
| `versionsOf(file)` | what is kept of a copy, by its place on this computer: `file`, `at`, `size`; `yours`, that a person wrote it to the device; and with it `wasCopy`, that it was the copy until `at` and the device never had it. The newest first |
| `takeBack(file)` | makes one of them the copy again, as an edit in its tab, with the bytes that its own tab shows where it has one. `false`, and `problem` says why: another length, no copy there |
| `keptFiles()` | how many there are of the connected device, and what they take: `folder`, `count`, `size` |

Nobody but you takes them away.

### A copy back to the device

`Device.files.write("/cfg/settings.csv")`, or *Write to the device…* on the open file, for the device that this copy is of and no other: a window that has a copy in front says which one it means, `write(path, copy)`, and where another device is there nothing is asked and nothing goes. The session has to say `allowChanges: true`, the firmware has to let the file be written, and the copy has to be as long as the device's file. Then

1. a person is asked, every time, with what is different: "limit: 21.5 on the device, 23 in your copy", or how many bytes. In a window without the two panels `TelemetryFilesQuestion { files: Device.files }` asks, or the program itself, where it handles `asked` for `question.what === "write"` and answers `TelemetryFiles.Write`; until then the call is `false`;
2. edits of the copy that are not saved are saved;
3. the device's file is read. If it is not what the copy was read from, or what a try before this one has left there, nothing is written, and it is asked about: a colleague may have changed it. One who does so while it is being read is not
   noticed: the device has no lock;
4. what the device has is kept on this computer, in `device versions` in the device's folder, under the time. If it cannot be, nothing is written. Each write that changes something keeps one, and the program never takes them away: the
   question says how many there are, what they take together, and shows them; so does the line in the log. `files.keptFiles()` has it for a window of your own: `folder`, `count`, `size`;
5. the file goes whole, the device is told to keep it, where it can, and it is read back.

| It ended | What there is then |
| --- | --- |
| written and read back | a line in the log, with where the old one is |
| the device refused it, or its file is another | the device has what it had; the reason, and *Write again…* |
| in the middle: refused, the line cut, a device that started anew | **the device's file may be part old, part new.** It stays among the problems, with the device's name and the time. *Write again*, or *Put back what it had*: also after a new connection, to that very device, and from where it was kept: when the device has another name since, or `files.folder` is another. Where that cannot be the window says why |
| whole, and then the line was cut | it says "not checked": nobody knows whether the device keeps it. Then as below |
| the device says that it has taken it, and reads back something else | a warning: it may have made its own of it. After one that stopped part way an error, for it may be part old, part new still |

Each of them stays among the problems until the file is written whole and has read back the same, also when Transfers is tidied, for as long as the program runs: started anew it knows nothing of it, and the old file is in `device versions`. It is there whoever has ended it: the line, the program or a person's *Cancel*. The way on goes on with what was ordered last: after *Put back what it had* that is *Put it back again*, and *Write your
copy* only where it is chosen by that name. What goes there are the very bytes that were asked about.

Once it is ordered *Edit* ends in its tab, and a view that reads the device's file again and again stops. The first *Undo* after it says that the device keeps what was written; the next one takes back the last step, in the copy alone.

A window with a toolbar of its own, and `toolsShown: false` for the tabs, has `tabs.write()` for the file in front, and `tabs.whyNotWrite`, why not now. With dialogs of its own for what is asked, and `questionsShown: false`, it can leave those it has no dialog for to
`TelemetryFilesQuestion { files: Device.files; kinds: ["write"] }`. It takes no room. `kinds` are the questions that it asks, `"copy"`, `"files"` and `"write"`, all three when nothing is said; `asking` is true while one is on the screen, `refused(words)` says what was pressed and could not be begun, and `closed()` that it has gone.

Nothing goes again by itself, and the copy for one device cannot go to another: each has [a folder of its own](#which-device-it-is), and `write()` takes the one of the device that is there. Of a device without an ID the question says so.

### What a cut has left on the device

After a break the file is read again by itself only when nothing is polled or recorded; otherwise press the button. When a write was cut and the same device is there again, known by its ID, the program reads that one file and compares it with the bytes that it had sent. It writes nothing by that, opens nothing and asks nothing: the words change where the cut stands already, among the
problems, on its row in Transfers and over the open file, and the log has one line.

| The device has | It says | What one can do |
| --- | --- | --- |
| what was sent, and had kept it | a line in the log, with where the old one is; the problem goes | |
| what was sent, and nobody heard whether it is kept, or the device never keeps that file | "has your copy, but may lose it when the device restarts" | *Write again…*, *Put away* |
| what it had before | "is as it was before: nothing of your copy is there" | *Write again…*, *Put away* |
| some of each | "is part old, part new" | *Write again…*, *Put back what it had…* |
| something else | "is neither your copy nor what it had before" | *Open the device's file*, *Write again…* |
| no such file, or one that cannot be read | that | *Check again* |

**Its bounds.** Whatever a person opens, saves or writes goes first, and *Cancel* ends it. It is read by itself at most twice for one cut, for ten seconds at the most, and only where the file took no longer when it was read before the write. A device without an ID is never read so by itself: a person who knows
that it is the one presses *Check it*, and the answer names the place. Somebody who writes the same file on the device meanwhile is not noticed, as before a write: the device has no lock. What is said is of the pieces as they were read.

For whoever builds a window:

- With a plot, a value on show, a recording, the Watchlist, an array, a live file, values beside the tree, or a request that the program makes itself, there is the button alone, *Check it (about 40 s)*, which reads as fast as a download and has the line meanwhile. Whoever begins to read meanwhile ends it for good, and waits for the one piece that is on its way: 0.3 s at the most. Where a piece takes longer, on a slow line with a device that gives 2 KiB at a time for one, it is not read by itself at all. A program that asks by itself more seldom than every two seconds is seen
  the first time it does.
- What the device had before a write, and what it was read to have, are written to this computer's disk in a thread of their own: a window does not stand still for it, and a recording goes on. A write to the device waits until the first of them is there. The end of the program waits too. One that is killed
  in that very moment has the older word of that file, or none, and the next write asks for that reason; so it is where the disk refuses, and until the program ends it still knows. A download puts the file itself in its place as before, in the thread of the window.

For a window of your own: `files.troubleOf(copy)` has the words and the ways of one file, `{ id, words, error, checking, ways }`, `goOn(id, way)` does one of them, and `troubleChanged` says when to ask again. Of a problem that has a second way `ProblemsModel` has its words in the role `also`; `also(key)` is the press.

## TelemetryPlot

```qml
TelemetryPlot { session: dev; paths: ["measure/Voltage", "measure/Current"]; interval: 100; timeSpan: 60000 }

TelemetryPlot {
    session: dev
    TelemetryCurve { path: "measure/Voltage"; color: "#58a6ff" }
    TelemetryCurve { path: "measure/Current"; multiplier: 10 }
}
```

| | |
| --- | --- |
| `paths`, `curves` | what is drawn, sixteen at most. The curves are the program's: none is taken off or dropped on by hand |
| `interval`, `timeSpan` | how often they are read, and how much is in view: 100 and 60000. The last ten minutes are kept, in memory |
| `following` | the newest readings stay in view, until a person moves the time |
| `problem` | why a curve is not drawn; said on the plot too |
| `traces` | the readings: `latest(path)`, `count(path)` |

Cursor, zoom, lanes for states, the device's limits and Measure are the Plot's of every
panel. `TelemetryTraces` is the same without the picture, for a `TracePlot` with a
header of your own: `TracePlot { traces: readings.traces; curvesFixed: true }`.

## TelemetryArray and TelemetryArrayPlot

```qml
TelemetryArray { id: wave; session: dev; path: "scope/Samples"; interval: 200 }
TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }

TelemetryArray { id: spectrum; session: dev; path: "scope/Spectrum" }
TelemetryArrayPlot { array: spectrum; step: 50; stepUnit: "Hz"; form: TelemetryArrayPlot.Bars }
```

One reading is one request, so the samples are what the device gave in one answer.
That they belong together is the device's to see to: **a getter that copies a finished
frame, not the buffer a conversion is filling.**

| Of `TelemetryArray` | |
| --- | --- |
| `interval` | 500; never faster than the device answers. One array of a session is on its way at a time, and after it the connection is left to everything else for as long as it took |
| `active` | whether it is asked for: on. Off, what was read last stays as it was. **May still change** |
| `values`, `count`, `unit`, `low`, `high` | the last reading as numbers, and what the device declares for them |
| `readAt` | when its answer came, by this computer's clock. **May still change** |
| `textAt(index)` | a number as text, with every digit. **May still change** |

| Of `TelemetryArrayPlot` | |
| --- | --- |
| `array`, `curveColor` | what is drawn, and in which colour |
| `first`, `step`, `stepUnit` | where each number stands, `first + index * step`; shown in the prefix that reads best, `ms`, `kHz`. A unit that takes no prefix, `%` or `min`, or that has one is shown as it is |
| `form` | `TelemetryArrayPlot.Line` or `TelemetryArrayPlot.Bars` |
| `from`, `to` | the value axis, where it is not fitted to the numbers |
| `cursor`, `cursorText` | the number under the pointer, or reached by the arrows, Home and End |

`TelemetryArrayView` is the graph alone, for a picture of one's own: the same `array`,
`first`, `step`, `stepUnit`, `form`, `from` and `to`, its looks in `curveColor`,
`gridColor`, `labelColor`, `cursorColor` and `font`, and `cursorText` for what is under the
cursor.

`TelemetryArrayStep` reads a step as a person types it, for a field of one's own. **It may still change.**

```qml
TextField { id: field; placeholderText: "0.1 ms" }
TelemetryArrayStep { id: typed; text: field.text }
TelemetryArrayPlot { array: wave; step: typed.step; stepUnit: typed.unit }
Label { text: typed.problem }
```

| Of `TelemetryArrayStep` | |
| --- | --- |
| `text` | a number or a fraction and its unit: `0.1 ms`, `1/6400 s`, `50 Hz`, `2` |
| `known`, `problem` | whether it says a step, and in words why not; `problem` is empty for an empty text |
| `step`, `unit` | for the plot, the unit without its prefix: 0.0001 and `s`. 1 and "" while no step is known |
| `placeText(index)`, `table(array)` | where a number stands, in the unit as it was typed; and the whole array for a spreadsheet, a title line, then place and value with a tab between |

Every peak is drawn, however many samples share a pixel. An array past one transfer
(64 KB) cannot be read yet, and no spectrum is computed here: what is drawn is what
the device gave.

## TelemetryArrayPanel

```qml
import QtCore

TelemetryArrayPanel { id: arrays; session: dev; Layout.fillWidth: true; Layout.fillHeight: true }
Settings { property alias path: arrays.path; property alias looks: arrays.looks }
```

A person chooses one of the device's arrays and sees it as a line or as bars, live or held still, and copies it for a
spreadsheet. **The panel may still change**, all of it.

**What one step is, the person types.** The device does not say how far apart its samples are, nor how wide a line of its
spectrum is. `0.1 ms`, `1/6400 s` or `50 Hz` in the field under the graph, and the axis, the cursor and what is copied speak in
it: the line at 781.25 Hz stands at `781.25 Hz`. Not typed, a number stands at its place in the array: 0, 1, 2.
A text that is no step stays in the field with the reason beside it, and the axis keeps the step before.

| Of `TelemetryArrayPanel` | |
| --- | --- |
| `path` | the array shown; "" until one is chosen |
| `interval`, `paused` | how often it is read, 500 ms; and whether the snapshot is held |
| `looks` | what a person said of each array, by its path: `{"scope/Samples": {step: "0.1 ms"}, "scope/Lines": {step: "50 Hz", bars: true}}`. The panel keeps it only while it lives, and stores nothing by itself: keep it in `Settings`, in a file or in a project, and give it back here |
| `looksEdited()` | a person changed `looks`: the time to keep it |
| `array` | the `TelemetryArray` it reads: `values`, `unit`, `readAt` |
| `problem` | why nothing is shown: no device, no array on it, none chosen, or what its `array` says |

**It reads only while it can be seen.** In a tab behind another, or in a minimised window, nothing is asked of the device; in
front again it goes on by itself. A single `TelemetryArray` does not look at that: it is read as long as it lives and is
`active`.

**On a slow line the array waits, not the Watchlist.** A snapshot of 256 floats is about 0.09 s of a line at 115,200 baud.
An array takes no more than half of the line: after one has come none is asked for until as long has passed, and the panel says
how often they come. What that leaves a Watchlist, in cycles a second, measured over an emulated line of that speed with the Plot
drawing two of its values:

| Snapshots a second: asked for, and coming | 4 values every 100 ms | 40 values every 100 ms | 4 values, as fast as they come | 40 values, as fast as they come |
| --- | --- | --- | --- | --- |
| the panel out of sight | 9.8 | 7.2 | 38.5 | 11.7 |
| 1, coming 1.0 | 9.1 | 6.2 | 34.2 | 10.2 |
| **2, the default**, coming 2.0 | 8.3 | 4.5 | 28.0 | 8.8 |
| 5, coming 3.5 to 4.5 | 5.8 | 3.8 | 18.8 | 6.8 |
| 10, coming 3.7 to 4.3 | 5.5 | 3.7 | 18.3 | 6.8 |

A Watchlist read every 200 ms keeps its pace with 4 values at any of these, and has 3.8 to 4.0 cycles of 4.8 with 40. Over TCP none of
this is felt.

### Show as a picture

`EndpointTreePanel`, `EndpointPanel` and `WatchlistPanel` have *Show as a picture* in the menu of a row that is an array of
numbers, or a number of one. They ask the program, which shows it where it wants to:

```qml
EndpointTreePanel { provider: dev.provider; onArrayPictureRequested: path => { arrays.path = path; tabs.currentIndex = 2 } }
```

The item is there only while somebody listens to `arrayPictureRequested(path)`, so a program without such a place has no
item that does nothing. It may still change.

## Recording

The packages the [15-minute page](YourDeviceIn15Minutes.md) installs hold it: it is built with
`--recording-and-serial`, as [the serial port](#over-a-serial-port) is.

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml_recording)
target_link_libraries(app PRIVATE TelemetryUX::qml_recording)
```

```qml
import Telemetry.Recording

TelemetrySession { id: dev; autoConnect: true; reconnectInterval: 5000 }
TelemetryRecorder {
    id: recorder
    session: dev
    file: "measurements.sqlite"
    paths: ["measure/Voltage", "measure/Current"]
    active: true
}
TelemetryHistory { id: past; recorder: recorder }
TelemetryHistoryPanel { history: past; paths: ["measure/Voltage"] }
```

The panel is a window for all of it: the runs to choose from, any value they have, a day of a week, every reading as CSV, and in words whether
the program records and what stopped it. [The 15-minute page](YourDeviceIn15Minutes.md#what-was-recorded) says how a person works with it. The
graph alone, in a window of your own:

```qml
TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
TelemetryHistoryPlot { id: today; history: past; paths: ["measure/Current"] }
ComboBox { model: today.runs; textRole: "title"; onActivated: index => today.selectRun(index) }
```

`reconnect: TelemetrySession.WhileRecording` in the place of the interval looks for the device only while something is recorded, which suits a program
with a person before it: *Disconnect* is a disconnect, and a night with a loose cable is recorded.

No plot has to be open to record, and a plot knows nothing of the file. A program that
does not import this links no SQL.

| Of `TelemetryRecorder` | |
| --- | --- |
| `file`, `filePath` | a name ending in `.sqlite` in the program's own data folder, or a whole path; and where that is. A recording that is there goes on as another run |
| `paths`, `interval` | what is kept, and how often each is: 1000. However often others have it read |
| `active` | a wish: it records while there is a device, and goes on in the same run when it is back, the time between a gap. Another device, or another description of it, is another run. A device is known by its ID, wherever it is; one that says none is taken for the same at the same address, and the run then says that it may be another one since. The address is known where the session opened the connection; one that a program in C++ opened itself is a run of its own. Each connection is a session of its own in the file |
| `recording`, `saved`, `runId` | whether it writes now, how many reads of this run are in the file, the run's name there |
| `problem` | why it does not record though it is active. It is tried again by itself |
| `stoppedUtcMs`, `stopReason`, `stopAdvice` | it had to stop though the device is there: since when, by the last reading that is in the file; why, "the disk is full"; and what a person can do. The program's log has it as a problem. When it can write again the same run goes on. 0 and "" otherwise. May still change |

| Of `TelemetryHistory` | |
| --- | --- |
| `recorder`, or `file` | what is being recorded, followed as it is written; or what was |
| `filePath` | where that is |
| `saveValues(file, paths, from, to)` | every reading as a table a spreadsheet opens (CSV), into a file named with its whole path: of the newest run, or with times of every run between the two, a `Date` or milliseconds each. Without `paths` all values, without times the whole run. A path that is not in it is a problem said by its name, and nothing is saved; nor is anything over a recording, by whatever name, or another database. It goes on in the background, one at a time, and the plots with it. True when it has begun. May still change |
| `saving`, `cancelSaving()` | how much of it is written, 0 to 1, or -1; and the way out, which leaves nothing. May still change |
| `finished(file, problem)` | it is there, `problem` being "", or why it is not. May still change |
| `size` | of the file, in bytes. May still change |

A history is the file, read once for every plot of it. What is looked at is each plot's
own: two of one history have their runs, values and zoom apart.

| Of `TelemetryHistoryPlot` | |
| --- | --- |
| `history`, `paths` | whose runs, and what is drawn of one where it has it. The rest is the plot's, as above |
| `runs`, `run`, `runIndex`, `allRuns` | the runs of the file, newest first, and the one shown: the newest, the one being written followed. A run is one entry and is drawn whole, however often its connection was lost: the time without one is a pause. Other `paths` of the recorder while it records are none: the line goes on. `title` of an entry is for a list; `device` is the ID of whose it is and `whose` what that is called now (*may still change*) |
| `selectRun(index)`, `selectAllRuns()` | another, or every run on one axis; it stays until another is chosen |
| `values` | what the run has |
| `problem` | why it cannot be read |

| Of `TelemetryHistoryPanel` | |
| --- | --- |
| `history`, `paths` | as the plot's; `paths` is what is drawn at first, and the person may take it off and draw others. May still change |
| `title`, `folded` | its name, "History", which folds it to one line where something else in the column takes the room. "" takes both away. May still change |
| `content` | controls of the program's own at the end of its line, written inside it. May still change |
| `traces` | a `RecordedTraces` of the program's own in the place of the panel's, made in C++: its runs and its words, and nothing is said of a recorder. May still change |
| `plot` | the plot it stands on. May still change |
| | Where the file has runs of more than one device its list of runs has them under their devices, those that said no ID under "Without an ID", and the button says whose the one shown is: "Today 14:20 · Pump 3" |
| `recordingDetail`, `showInFolderRequested(localPath)` | a line for the tip of the run that is written, and what *Show in folder* asks for. May still change |

`TelemetryHistoryTraces` is the same without the picture, for a plot of one's own. Its `missing` says that there is no such file and
nobody here records into it: it is looked for every five seconds. May still change.

The exact values are kept, with their units, ranges and enum names, in the file format
of the [Telemetry Client](https://github.com/shpegun60/telemetry-qt-client): it opens
what any program recorded. The format is compact (about 36 bytes a sample on disk, every index counted); a recording of an older format is refused in words and not read. The engine alone, without QML, is
[`TelemetryUX::recording`](../lib/recording/README.md).
