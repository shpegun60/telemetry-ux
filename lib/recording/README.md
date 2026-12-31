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
| [`RecordingStore.hpp`](Telemetry/Recording/RecordingStore.hpp) | writes one run: the sessions with their values' paths, types, names, units and ranges, then frames of exact bytes. One worker thread, a bounded queue: a pause of the disk is waited out, a disk that does not keep up stops it with the reason, nothing is dropped |
| [`RecordingHistory.hpp`](Telemetry/Recording/RecordingHistory.hpp) | `HistoryReader` reads ranges, envelopes, changes of a state, a reading at a time and the catalogue of series, from a file that may still be written; `write()` makes a table of every reading (CSV), a slice at a time, others being answered in between, over no recording and no other database, and `count()` says how many rows it will have |
| | `start()` with the `runId` of a run that is in the file goes on with it: after a disk that was full, say. Why a session of it began (`RecordedSession::reason`) comes back in `HistoryRun::reason`; one that began because other values were chosen, with its first reading within about two of the ones before or after it (and a quarter of a second, for a computer that stands still), is no break of the run (`goesOnFrom`) |
| [`LocalPath.hpp`](Telemetry/Recording/LocalPath.hpp) | which names are taken: a name ending in `.sqlite` inside an existing folder, with no link on the way |

`folder` and `file` say where: `{"C:/data", "2026/pump 3.sqlite"}`. Folders inside it
are made. A host that keeps recordings in a layout of its own checks that before.

## What one recording takes, and how long a pause of the disk it rides out

The numbers are in `RecordingStore.hpp`, once; the reader's catalogue and the Trend follow them.

| | |
| --- | --- |
| Values of one session | 8,192 (`recordingValues`), a full Watchlist |
| Their description in memory: paths, units, ranges, names of enums | 16 MiB (`recordingDescriptionBytes`), 2 KiB a value. 8,192 values under paths of 200 characters take about 5 MiB. `recordableValues()` says how many of a list's values fit |
| Runs and sessions one `Catalog` lists, however many values each has | 4,096 (`recordingSessions`). Of their values it brings the newest 8,192 and says which sessions are whole; `Values` reads another session's, or with session 0 every path one run ever had, `paths` finds up to 64 values in every run |
| Sessions a frame may belong to | the last 4 (`recordingOpenSessions`): a frame of an older one is refused, and what that one declared is no longer kept |
| What waits for the disk | 32 MiB (`recordingQueueBytes`, `RecordingLimits::queuedBytes`), some 30,000 requests of up to 32 values, and no count of requests unless the host asks for one |
| A file another program holds locked | asked for again for 30 s (`RecordingLimits::lockedMs`) at the start of each transaction, then the recording ends with SQLite's words. Opening the file waits a second, or as long as `RecordingLimits::openLockedMs` says: for a run that goes on after a break, so that a backup at that moment does not end it |

At the worst a recording holds these 32 MiB, one more description of a list while it is written, and the 16 MiB of
the file's pages the writer keeps in memory. The full queue was measured as 36 MiB of the process.

How long a pause that is follows from the rate of the requests. Measured on 24 and 25 December 2026, two or
three times each, with the Telemetry Client and an emulated device on the same computer (Windows 11, an NVMe disk), the
file held by a second connection, polling going on, other checks running beside some of them:

| Read | Requests a second | The queue holds | Empty again after a pause of 10 s |
| --- | --- | --- | --- |
| 2,048 values, nothing between the reads | 1,230 to 1,245 | 24 s | 2.0 to 2.3 s |
| 8,192 values, 100 ms between the reads | 530 to 620 | 49 to 57 s | 0.9 to 1.0 s |
| 1,024 values, once a second | 33 | 15 min, by the rate | 0.1 s |

A pause that is a locked file ends the recording after `lockedMs`, whatever the queue still holds. At a slow rate the
queue alone would be a quarter of an hour in which nothing is saved. `Progress::lockedMs` says that the file is waited
for and how long already, so that a program can tell its user, about once a second.

**The writer has to be faster than the reads**, or the queue fills after the pause. A value's readings lie together in
the file, so each request touches up to 32 pages of it, and what a page costs is how often it is written. Up to 1,024
requests that wait go into one transaction, which ends sooner when nothing waits; a checkpoint comes every 32 MB, and
the `-wal` file, which goes on to the end of the transaction, grew to 46 to 55 MB at full speed. The store alone, given requests of 32 values as fast as it takes them, up to
1.9 million values in the file: 4,000 to 7,000 requests a second with 2,048 values, 2,000 to 7,000 with 8,192, the
fewer the longer the file. With transactions of 64 requests and a checkpoint every 4 MB, as until 1.2.0, it fell to
500 to 850 with 2,048 values, fewer than are read at full speed.

A disk that is slower than the reads fills the queue in the end: the recording takes no more, writes what
it holds and ends as `RetainedAtCapacity`. A store being destroyed waits for a locked file no longer than a second.

**A table of every reading** (`HistoryReader::write`): ten million rows of two values, 455 MiB, took 24.5 s on that computer
(27 December 2026), and the process 5 MiB more than before. The thread that asked stood 8 ms at most; other questions to the same
reader were answered within 20 ms as a rule and once within a second, while the rows were counted.

**A computer that sleeps** stops the steady clock on Linux, and with it the times of the frames. The store adds what was slept since the run
began (`CLOCK_BOOTTIME` less `CLOCK_MONOTONIC`), so that the readings after a night are drawn in the morning and not on the evening before. On
Windows and macOS that clock goes on, and nothing is added. It is the store the run began in that knows this: a run that another
`RecordingStore` goes on with after a sleep, in the same program, has the readings after it too early by that time. Keep one store for a run.

**What is waited out** is a disk that is slow or pauses, and SQLite's own lock, as another program holds it that
writes the database or copies it with SQLite. A program that locks bytes of the file or of its `-wal` for itself, which
Windows lets it, is neither: the write fails, and the recording ends at once with SQLite's *disk I/O error*, everything
written before it kept.

From QML it is `TelemetryRecorder`, `TelemetryHistory` and `TelemetryHistoryPlot`
(`TelemetryUX::qml_recording`): [A device's program in QML](../../doc/QmlElements.md#recording).

The file's format is version 7, the compact layout, the Telemetry Client's: it opens
what any program recorded. A run is named by an integer, its UUID kept once; a sample
is one row of a table keyed by (run, session, value, sequence, ordinal), so a value's
readings are one range of one B-tree, and it has no time of its own: the time is its
batch's end (`batches.end_ns`), found by the sequence. A recording of 15 samples a
batch costs about 36 bytes a sample on disk, with every index (version 6: 215).
**Recordings of an older format (versions 1 to 6) are refused in words, never read and
never converted**: `HistoryResult::oldPaths` is set and `recordingOldPathsWords()` is
the text. The Client's
[RECORDING_STORAGE.md](https://github.com/shpegun60/telemetry-qt-client/blob/main/doc/RECORDING_STORAGE.md)
describes the tables. [`tests/recording`](../../tests/recording/README.md) holds it.
