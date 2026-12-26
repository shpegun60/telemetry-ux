# The library by its layers

Each layer links only what is under it. A program takes the one it needs, and gets
nothing else linked with it.

```text
 qml · qml_recording · qml_serial                      what a program declares in QML     Qt Quick
 configurator · style · dynamic_configurator ·         the panels, their looks and        Qt Quick
   qt_connection                                       their models
──────────────────────────────────────────────────────────────────────────────────────────────────
 reading                                               who wants which value how often    Qt Core, SDK session
 values                                                what a device's values are         Qt Core, SDK workbench
 recording                                             files                              Qt Core, Qt SQL
 core                                                  paths, what a reading is, the log  Qt Core
```

Each target has a directory: `lib/core`, `lib/values`, `lib/reading`, `lib/recording`, `lib/dynamic_configurator`
and `lib/qt_connection` hold their headers as `Telemetry/UX/X.hpp` under it, so a target sees only the headers of
what it links; `lib/qml` holds the panels (`configurator`, `style`) and what a program declares in QML.

| Component | Built with | What is in it |
| --- | --- | --- |
| `core` | any of the others | `PathGrammar`, `WatchKey`, `WatchFrame`; `LogModel`, `ProblemsModel`: what happened and what is wrong now |
| `values` | `READING`, or what needs it | `PathValue` (a path on one device: its type, place, range, names), `DynamicWatchlist` (polls many values in grouped reads), `WatchFormat`, `StatusWords` |
| `reading` | `TELEMETRY_UX_BUILD_READING` | `ValueReader`: one typed cache of the newest readings, an interval for each that asks, writes with their read-back. `ConnectionReading`: the session as its readers share it, without panels. `SessionProblems`: a connection's problems |
| `recording` | `TELEMETRY_UX_BUILD_RECORDING` | `RecordingStore`, `RecordingHistory` ([lib/recording](../lib/recording/README.md)) |
| `configurator`, `style` | `TELEMETRY_UX_BUILD_CONFIGURATOR`, on by default | the panels of `Telemetry.UX` and the style `TelemetryDark`, over any provider; no SDK |
| `dynamic_configurator` | `TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR` | the panels' models over an admitted Workbench |
| `qt_connection` | `TELEMETRY_UX_BUILD_QT_CONNECTION` | the panels over the SDK's Qt session |
| `qml` | `TELEMETRY_UX_BUILD_QT_CONNECTION` | [`TelemetrySession` and the elements](QmlElements.md) |
| `qml_recording` | both `QT_CONNECTION` and `RECORDING` | `TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPlot` |
| `qml_serial` | `TELEMETRY_UX_BUILD_SERIAL` | [`SerialLink`](QmlElements.md#over-a-serial-port); Qt Serial Port and the SDK's `qt_serial_transport` |

The graphics card draws the curves of the plots with Qt Canvas Painter, a module of Qt under the GPL or a bought licence,
and `configurator` hands it to every program over it. `-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF` builds the panels without
it: the processor draws the curves then. What that means for a program given to others, and for the plot:
[Your device in 15 minutes](YourDeviceIn15Minutes.md#given-to-others).

`style` is a component name of its own for `find_package`, and the same package as `configurator`
(`COMPONENTS configurator style` works); a program links `TelemetryUX::style` itself to select
it. A static module has no plugin, so a program that loads `Telemetry.UX` types (the Plot, the
Device tree) calls `telemetry::ux::registerQmlTypes()` once before loading QML.

An option builds what it stands on. Any of them alone is a package:

```sh
cmake -S . -B build -DTELEMETRY_UX_BUILD_CONFIGURATOR=OFF -DTELEMETRY_UX_BUILD_READING=ON
```

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS reading)
target_link_libraries(logger PRIVATE TelemetryUX::reading)   # Qt Core and Network, no more
```

What cannot be had says why, for what was asked: "qml: this package was built without
it (TELEMETRY_UX_BUILD_QT_CONNECTION)", "reading: it needs values, and it needs the
Telemetry SDK's workbench".

A program without QML reads, watches and writes like this; `tests/packages/reading.cpp`
is the whole of one:

```cpp
ConnectionSession session;
ConnectionReading connection(session);
ValueReader reader(connection);
reader.add("measure/Voltage", client);     // client.take(state) at every change
reader.write("device/Config.gain", 2.5);
```

One that keeps a log links `TelemetryUX::reading` too:

```cpp
LogModel log;
ProblemsModel problems(&log);
SessionProblems adapter(&session, &problems);
QObject::connect(&log, &LogModel::added, [](const QVariantMap& line) { qInfo().noquote() << line["timeText"].toString() << line["line"].toString(); });
```

The names of `core`, `values` and `reading` are not promised yet: they are settled with
the rest of the API, at the end of the libraries' consolidation.

## The rules

- Includes go down only, and a layer under the line includes no module of Qt but its own.
  The compiler would let it: Qt's modules share one include directory.
  [`tests/packages`](../tests/packages/README.md) reads every include, then builds,
  installs and finds each configuration, and checks what a program over one component
  is linked with.
- The panels and the QML elements are two users of one reading; neither is under the
  other. Where both are on one session they take turns and share what is read.
- The browser's elements ([web](../web/README.md)) are a presentation of their own over
  the SDK's TypeScript client. They share no code with these layers.
