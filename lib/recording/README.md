# Recordings of a device's values

One SQLite file, the exact values, a writer that never blocks the window and a reader
that reads while it writes. QtCore and QtSql only: it knows no device, no SDK and no
QML, so a program of any kind may keep and read recordings with it.

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS recording)
target_link_libraries(app PRIVATE TelemetryUX::recording)
```

Built with `TELEMETRY_UX_BUILD_RECORDING=ON`; off, and a program without it links no
SQL.

| Header | |
| --- | --- |
| [`RecordingStore.hpp`](Telemetry/Recording/RecordingStore.hpp) | writes one run: the sessions with their values' paths, types, names, units and ranges, then frames of exact bytes. One worker thread, a bounded queue: a disk that does not keep up stops it with the reason, nothing is dropped |
| [`RecordingHistory.hpp`](Telemetry/Recording/RecordingHistory.hpp) | `HistoryReader` reads ranges, envelopes, changes of a state, a reading at a time and the catalogue of series, from a file that may still be written |
| [`LocalPath.hpp`](Telemetry/Recording/LocalPath.hpp) | which names are taken: a name ending in `.sqlite` inside an existing folder, with no link on the way |

`folder` and `file` say where: `{"C:/data", "2026/pump 3.sqlite"}`. Folders inside it
are made. A host that keeps recordings in a layout of its own checks that before.

From QML it is `TelemetryRecorder`, `TelemetryHistory` and `TelemetryHistoryPlot`
(`TelemetryUX::qml_recording`): [A device's program in QML](../../doc/QmlElements.md#recording).

The file's format (version 6) is the Telemetry Client's: it opens what any program
recorded. The Client's
[RECORDING_STORAGE.md](https://github.com/shpegun60/telemetry-qt-client/blob/main/doc/RECORDING_STORAGE.md)
describes the tables. [`tests/recording`](../../tests/recording/README.md) holds it.
