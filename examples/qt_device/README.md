# A program of one's own for one device

The project that `tools/create_project.py --target qt-device` makes, with the name you give it. A person copies these files, so there
is nothing in them for this repository's sake.
[Your device in 15 minutes](../../doc/YourDeviceIn15Minutes.md) goes through them.

| File | |
| --- | --- |
| [`Device.qml`](Device.qml) | the connection, one for the whole program |
| [`Main.qml`](Main.qml) | the window: a value, a write, a Command, a plot, the device's files, the log |
| [`Heating.hpp`](Heating.hpp), [`Heating.cpp`](Heating.cpp) | a class of one's own in C++, asking the device by names |
| [`Rules.js`](Rules.js) | logic in JavaScript |
| [`main.cpp`](main.cpp) | shows the window, or what is wrong with it |
| [`CMakeLists.txt`](CMakeLists.txt) | a usual Qt project with one line about the device |
| [`CMakePresets.json`](CMakePresets.json), [`.gitignore`](.gitignore) | the Debug build; what git leaves out |
| `device/descriptor.bin` | not here: the device's description, with which the program works with [only its firmware](../../doc/YourDeviceIn15Minutes.md#any-firmware-or-only-one). None of the files above changes for it |

`CMakeUserPresets.json`, with the folders of the libraries on this computer, is written by the creator. The device to try it with is
[training_device](../training_device/README.md). [`tests/qt_device`](../../tests/qt_device/README.md) works the window against it.
