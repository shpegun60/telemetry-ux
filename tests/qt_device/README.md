# The starter, as a newcomer meets it

[`run.py`](run.py) builds [the example](../../examples/qt_device/README.md) against the
installed packages, starts its device as the program it is, and works its window,
unchanged, over TCP. No board.

```sh
python3 -B tests/qt_device/run.py --build-dir /tmp/qt-device \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `device`, `qt_device_server` and `qt_connection`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION`.

What it holds: the device alone takes what it should and refuses what it should
not, a value that is no number and a mode it does not have too; the window
connects at start and shows the reading with its unit; the room warms up; the
slider has the device's range, and two quick presses of it end at the second
place; the button restarts the device, whose uptime begins again; the tree, the plot and the Watchlist stand beside it, the Watchlist filled, the
plot drawing by itself; the
device stopped is said, and started again it is found by the window's button. A
QML warning fails it.

It also holds [the page](../../doc/YourDeviceIn15Minutes.md) to the example: every block
of code under a file's name must stand in that file word for word.

[`page.py`](page.py) follows the page itself, from an empty directory: it reads the
commands out of it and runs them in their order - the clones from local checkouts,
the packages built and installed, the project made and built - starts both
programs, makes the change the page proposes with the page's own lines, and the
window must show the new value. CI runs it as a job of its own.

```sh
python3 -B tests/qt_device/page.py --work /tmp/page --sdk /path/to/telemetry-sdk --qt /path/to/qt
```
