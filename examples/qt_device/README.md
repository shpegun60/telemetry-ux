# Your device and its window

A thermostat and a window for it: the smallest pair of programs worth starting
from. [Your device in 15 minutes](../../doc/YourDeviceIn15Minutes.md) goes through
them step by step; `tools/create_project.py --target qt-device` makes a project of
your own out of them.

| File | |
| --- | --- |
| [`Device.hpp`](Device.hpp) | the device: its data, its rules, what is served under which names. Nothing in it knows of a computer; a firmware takes it as it is |
| [`device.cpp`](device.cpp) | the device run on this computer, answering on TCP port 5577 |
| [`Main.qml`](Main.qml) | the window: widgets of its own and a plot beside two ready panels |
| [`window.cpp`](window.cpp) | starts it |
| [`CMakeLists.txt`](CMakeLists.txt) | two programs; the window does not include the device, it learns it when it connects |

```sh
cmake -S examples/qt_device -B build -G Ninja -DCMAKE_PREFIX_PATH="/path/to/sdk;/path/to/ux;/path/to/qt"
cmake --build build
build/thermostat-device    # and in another terminal
build/thermostat-window
```

Both take another port as their argument. [`tests/qt_device`](../../tests/qt_device/README.md)
runs the pair and works the window.
