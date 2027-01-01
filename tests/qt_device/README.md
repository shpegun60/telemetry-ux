# The starter, as a newcomer meets it

[`run.py`](run.py) builds [the template](../../examples/qt_device/README.md) of `tools/create_project.py` and
[the training device](../../examples/training_device/README.md) against the installed packages, starts the device as the program it
is, and works the window, its files unchanged, over TCP. No board.

```sh
python3 -B tests/qt_device/run.py --build-dir /tmp/qt-device \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `device`, `qt_device_server` and `qt_connection`, the UX prefix `TELEMETRY_UX_BUILD_SERIAL`.

What it holds: the device alone takes what it should and refuses what it should not, a value that is no number too; the window connects
from its bar, by the keyboard; the reading, the script, the slider with the device's range; the class in C++ reads, changes and
writes, and says what the device refused; the Command; the plot draws both values; a window of 480 px has everything inside; the device
stopped is said and found again without a hand; the settings file is opened, changed by another program and written back,
asked about, and the slider stands where it says, or the device refuses it and has what it had; the lines that the page has for that stand in the window as
they are: its button, the one that holds a write back while it is too warm, when the arrow has to be grey, and each one for `Device.qml`; a second program is told that the device is taken; and with another firmware the
window says which names it does not have. Then a device that counts what it is asked to change, and may say no: every control is
pressed, and the line under the buttons says what became of the thing done last, whoever did it. A QML warning fails it.

The same window is built once more without the line `allowChanges: true`, which the page calls a program that only shows. Every control is
pressed by the mouse and the keyboard, off or not, and the C++ class is called by itself: the device must count no write and no call.
A file can be looked at there, and no word of changing one is in the window.
The slider, pulled over its whole range and back, is one write at the device, and each step of a key is one.

It also holds [the page](../../doc/YourDeviceIn15Minutes.md) to the template: every block of code under a file's name must stand in
that file word for word, and so must the ones in the training device's README. The two lines with which that one adds a value to a device of
one's own are put into a copy, and it is built.

[`made.py`](made.py) takes what the creator makes [from a device's own values](../../doc/ProjectStarter.md#made-for-your-own-device): seven
programs, from the training device's description and from one with a value of every kind ([`Kinds.hpp`](made/Kinds.hpp)), for the network, a
serial port and both, with and without writing, for any firmware and only one, with 65 values, with none, in a folder with a space in its
name. Each is said beforehand with `--plan`, which must write nothing and be true; made; built by its own preset without a warning, qmllint's among them; started by itself, when
it must say nothing; and started with [a check inside](made/inside.cpp), its files unchanged. Every value in the window is the device's, with
not more digits than it has. A slider is one write when it is let go, none where it began or when the device went away meanwhile; a list, a check box and a
typed number go back when the device says no, and the window says why; what is being typed stays. At four sizes nothing goes past an edge;
as wide as it opens the window fits a screen of 768 pixels, and where the log is folded for that, a click on its line opens it.
A program for only one firmware refuses the next. One is built with the file that `--here` writes. It also holds the words that no Field may
have for a name to the installed Qt, and the two files with descriptions to the devices they are of.

```sh
python3 -B tests/qt_device/made.py --build-dir /tmp/made \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

One or more of the names in `CASES` at the end run only these and keep the project; `TELEMETRY_SHOTS=<folder>` keeps pictures.

[`page.py`](page.py) follows the page itself, from an empty directory: it reads the commands out of it and runs them in their
order - the clones from local checkouts, the packages built and installed, the project made and built - starts the program, then adds
what the page tells to add, with the page's own lines: a panel, a value, `autoConnect`, a recording, a second device. On Windows it
makes the folder to give to others too, and starts the program there without Qt on `PATH`. Then it takes every way to join the
libraries to a project of one's own that stands on the page: the page's lines are put into the files in [`wizard`](wizard), which are
what *Qt Quick Application* and *Qt Widgets Application* of Qt Creator 20.0.2 write, and each program is built and shows the device's
value; the libraries as submodules without a warning of CMake's; each way over a serial port that is not there, too, which it has to
say. Where the libraries are stands in the project, or beside it in `CMakeUserPresets.json`, and in no variable of the computer. Each program has its
device taken away and brought back, and finds it by itself. And what the page does by hand: a description fetched, a client's code made. CI runs it as a job of its own, on Linux.

```sh
python3 -B tests/qt_device/page.py --work /tmp/page --sdk /path/to/telemetry-sdk --cobs /path/to/cobs --qt /path/to/qt
```
