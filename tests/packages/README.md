# The layers and the package

[`run.py`](run.py) holds [the library's layers](../../doc/Layers.md) and every
configuration of its package. No board and no window.

```sh
python3 -B tests/packages/run.py --build-dir /tmp/packages \
  --sdk-prefix /path/to/sdk --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`. `--ux-build` names a build
tree of the library to go through the configurations in, so what it has compiled is not
compiled again.

- No file of `core`, `values`, `reading` or `recording` includes a layer above its own or
  a module of Qt it is not given.
- No property, signal, function, id or variable in the `.qml` and `.js` files of `lib` and `examples` is called by
  a reserved word, the ones of ECMAScript 3 included (`short`, `int`, `final`, `native`...): the program takes many of
  those, but Qt Creator's editor says "Expected token `identifier'" and understands nothing more of the file.
- Six packages from the options alone - recordings, the view (these two with no SDK in
  reach), reading with recordings, the panels, everything, and the view without Qt Canvas Painter - are configured,
  built and installed, each component asked for by its name: the ones it has are found,
  the others say one reason, for what was asked. Asked for none, the view is there, or all
  there is. A package whose SDK is missing says that.
- Each package has every file its modules' `qmldir` names, for the tools that read the
  installed QML, and every header it installs compiles from it alone
  ([headers](headers/CMakeLists.txt)): a header that includes one the package does not
  have fails here.
- The view without Qt Canvas Painter (`TELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF`) is built, found and used by a program on
  a Qt that has not that module, and no file and no library of the package names it. The program draws a plot
  (`tests/qml_package/OwnPlot.cpp`) and passes the same checks over both views. What it takes along when it is given to
  others - on Windows the folder `windeployqt` makes, from which the program is run with nothing of Qt in reach;
  elsewhere the libraries it loads - has this one part of Qt that is under the GPL or a bought licence alone with the
  one view, and none with the other.
- A program over one component links that and nothing else of Qt: paths with Qt Core; a
  recording with Qt Core and SQL; a device read, watched, written and read again after a
  disconnect, with Qt Core and Network.
