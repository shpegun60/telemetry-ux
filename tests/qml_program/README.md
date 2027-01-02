# A program's connection and its first window

What [your device in 15 minutes](../../doc/YourDeviceIn15Minutes.md) gives a program of one's own beside the elements:
`TelemetryConnectionBar`, `TelemetrySession.missing` and `trying`, `<Telemetry/Program.hpp>` and `telemetry_program()`.

```sh
python3 -B tests/qml_program/run.py --build-dir /tmp/qml-program \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix `TELEMETRY_UX_BUILD_QT_CONNECTION`. No board, no
serial port, no window on the desktop, and nothing of this computer's settings.

[`run.py`](run.py) first configures eleven small projects: three that are right, one of them with a QML file that the build makes, and eight with a slip in the line
`telemetry_program()`, each of which has to stop with words that say what to write. Then the scenarios, each in a process of its own:

| Scenario | It holds |
| --- | --- |
| `missing` | what every kind of element names and the device does not have, told once for all that a device brings; an element that goes, moves or finds its path; nothing while there is no device |
| `reason` | tried again every 50 ms, the reason never goes away and `trying` never says no; closed, opened anew, without `reconnectInterval` |
| `program` | a connection that the program opens itself: each attempt of its own, with the reason of that one alone |
| `network` | an address and a port typed, Enter, the state, the end; all of it by the keyboard |
| `steady` | the bar while nobody answers: the same words, the same button, the same height at every attempt |
| `went` | a device that was there is looked for: its name and where, the same words at every attempt, *Stop looking*, and by hand after it |
| `named` | what is missing, in words: one, two, four, six names |
| `serial` | the ports by what they are, one chosen by the keyboard, one typed, one unplugged, none there; another baud rate |
| `typed` | COM1 typed where there is a COM10 stays COM1, and 10000 baud is not 1000000 |
| `offered` | the only port on USB in the empty field: plugged in while the window stands or before, once, never over what was typed, cleared or named by the program, and not at the next start after it was cleared; nothing connects by it |
| `kept` | with `autoConnect`, twelve ways through the bar and what the next start does: the offered port only seen, passed through or left beside another baud rate connects to nothing; typed, picked or connected with, it does. Nor does the port of a program that began elsewhere |
| `field` | the list while ports come and go: the row stays; a port typed in another way has its row; the text for a screen reader; a deleted baud rate; the list once connected |
| `looking` | while the ports are on screen they are looked for without waiting; until they are known none is said to be missing |
| `back` | from the port to the network and back, both ways round, by a person and by the program, whichever way the program names the link; a list of links that goes, comes and loses one |
| `memory` | the last choice at the next start, for each device by itself; where `autoConnect` goes |
| `shared` | two devices under one name of the settings, and a program without a name: a warning each |
| `last-ones` | the last devices under the address: their names, where and when, eight, one row for each; a row fills the fields and connects nothing; "host:port" typed and pasted |
| `guests` | who was at each port last: "was here" and when, never "is"; none for one without an ID; a name given since; two boards of one kind with their signs; there at the next start too; it is where the connection stood, whatever port or way is named for the next one; "was here" and the time whole from 280 px on, with a German, an Arabic and a short name; and after midnight "yesterday" |
| `silent-line` | a device at a port that says nothing any more while its values are read is given up after ten seconds, and a line that loses its answers is said to do so, whole at every width |
| `slow` | how much of a slow device's description has come |
| `widths`, `widths-large` | from 280 to 1,600 px, in eight states: no word cut, nothing over anything else, nothing past the edge; the same in letters of 13 pt |
| `elsewhere` | a link the program has by itself |
| `serial-only` | `network: false`: a device with a serial port alone, whatever was chosen before; two ports are two ways |
| `plain` | each panel in a plain `ApplicationWindow` in a light desktop's colours, as Qt Creator's wizard makes one: every text 4.5:1 or better against what it stands on |
| `first` | the window made, one that forgot `visible: true`, and six that cannot be made: which file, which line, why; the program ends with 1 |

`TELEMETRY_SHOTS=<folder>` keeps the pictures of `widths` and `first`.
