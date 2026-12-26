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
stopped is said and found again without a hand; a second program is told that the device is taken; and with another firmware the
window says which names it does not have. Then a device that counts what it is asked to change, and may say no: every control is
pressed, and the line under the buttons says what became of the thing done last, whoever did it. A QML warning fails it.

The same window is built once more without the line `allowChanges: true`, which the page calls a program that only shows. Every control is
pressed by the mouse and the keyboard, off or not, and the C++ class is called by itself: the device must count no write and no call.
The slider, pulled over its whole range and back, is one write at the device, and each step of a key is one.

It also holds [the page](../../doc/YourDeviceIn15Minutes.md) to the template: every block of code under a file's name must stand in
that file word for word, and so must the ones in the training device's README.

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
