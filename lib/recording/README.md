# Recordings of a device's values

One SQLite file, the exact values, a writer that never blocks the window and a reader
that reads while it writes. QtCore and QtSql only: it knows no device, no SDK and no
QML, so a program of any kind may keep and read recordings with it.

```cmake
find_package(TelemetryUX 0.1.0 CONFIG REQUIRED COMPONENTS recording)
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

## From QML

```cmake
find_package(TelemetryUX 0.1.0 CONFIG REQUIRED COMPONENTS qml_recording)
target_link_libraries(app PRIVATE TelemetryUX::qml_recording)
```

```qml
import Telemetry
import Telemetry.Recording

TelemetryRecorder {
    id: recorder
    session: dev
    file: "measurements.sqlite"
    paths: ["measure/Voltage", "measure/Current"]
    interval: 1000
    active: true
}
TelemetryHistory { id: past; recorder: recorder }
TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
```

| Of `TelemetryRecorder` | |
| --- | --- |
| `session`, `paths`, `interval` | what is kept and how often, in milliseconds, however often others have it read |
| `file`, `filePath` | a name in the program's own data folder, or a whole path; and where that is. A recording that is there goes on as another run |
| `active` | a wish: it records while there is a device, and goes on when it is back. The time between is a gap |
| `recording`, `saved`, `runId` | whether it writes now, how many reads of this run are in the file, and the run's name there |
| `problem` | why it does not record though it is active. It is tried again by itself |

| Of `TelemetryHistory` | |
| --- | --- |
| `recorder` or `file` | what is being recorded, followed as it is written; or what was |
| `runs`, `run`, `selectRun(index)`, `selectAllRuns()` | the newest run opens by itself; another, or every run on one axis |
| `values` | what the run has |
| `error` | why it cannot be read |

No plot has to be open to record, and a plot knows nothing of the file: it draws what
the history reads. Closing the window loses nothing that was read.

The file's format (version 6) is the Telemetry Client's: it opens what any program
recorded. The Client's
[RECORDING_STORAGE.md](https://github.com/shpegun60/telemetry-qt-client/blob/main/doc/RECORDING_STORAGE.md)
describes the tables. [`tests/recording`](../../tests/recording/README.md) holds it.
