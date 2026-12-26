# The lines that bring a device into a Qt program you have

Each file is a few lines to put into a project, as [the page](../../doc/YourDeviceIn15Minutes.md#join-it-to-a-project-of-your-own) shows them,
and says where they go. **This is the one place they are written:** the page quotes them word for word, and so may a window that shows
them. [`tests/qt_device`](../../tests/qt_device/README.md) holds the page to the files, puts the page's lines into the projects that Qt
Creator's wizards write, builds and runs them, takes the device away and brings it back; [`tests/qml_serial`](../../tests/qml_serial/README.md)
does the last over a serial port.

| Qt Quick | Where it goes |
| --- | --- |
| [`quick/libraries.cmake`](quick/libraries.cmake) | `CMakeLists.txt`, after `find_package(Qt6 ...)` |
| [`quick/link.cmake`](quick/link.cmake) | `CMakeLists.txt`, at its end |
| [`quick/style.cpp`](quick/style.cpp) | `main.cpp`, before the engine; with `#include <QQuickStyle>` |
| [`quick/import.qml`](quick/import.qml), [`quick/device.qml`](quick/device.qml) | `Main.qml`: on top; inside the window |
| [`quick/label.qml`](quick/label.qml) | `Main.qml`, where the value is to stand |
| [`quick/serial.qml`](quick/serial.qml) | in the place of the line with `host`; with `import Telemetry.Serial` |

| Qt Widgets | Where it goes |
| --- | --- |
| [`widgets/libraries.cmake`](widgets/libraries.cmake) | `CMakeLists.txt`, after `find_package(Qt6 ...)` |
| [`widgets/link.cmake`](widgets/link.cmake) | `CMakeLists.txt`, at its end |
| [`widgets/include.hpp`](widgets/include.hpp), [`widgets/member.hpp`](widgets/member.hpp) | the window's header: on top; among its members |
| [`widgets/device.cpp`](widgets/device.cpp) | the window's constructor, at its end; with `#include <QLabel>`, `#include <QStatusBar>` and `#include <QTimer>` |
| [`widgets/serial.cpp`](widgets/serial.cpp) | in the place of the line with `connectTcpReference`; with `#include <integration/qt/SerialTransport.hpp>`, and the component `qt_serial_transport` beside `qt_connection` |

What stands for something of yours: `C:/libraries/sdk` and `C:/libraries/ux`, the folders of the installed libraries; `appMyWindow` and
`MyWidgets`, the program; `127.0.0.1` and `5577`, or `COM6`, where the device is; `room/Temperature`, a value it has.
