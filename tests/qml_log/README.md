# The log and the problems of a program

What `TelemetrySession.log`, `TelemetryProblem`, `TelemetryLogPanel`, `TelemetryProblemsPanel` and
`TelemetryProblemsButton` give a program of one's own ([QmlElements](../../doc/QmlElements.md#the-log-and-what-is-wrong-now)), over
the installed packages. No board, no window on the desktop.

```sh
python3 -B tests/qml_log/run.py --build-dir /tmp/qml-log \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix `TELEMETRY_UX_BUILD_QT_CONNECTION`.

[`models.cpp`](models.cpp) links `TelemetryUX::core` alone, as a program without a window does:

| Scenario | It holds |
| --- | --- |
| `once`, `cost` | ten thousand events in one turn are one change of the list, and what a thousand cost |
| `joined` | quick writes of one value are one line, two sliders are two, and so are two sources with the same words, a refusal has its own, and what happened in between keeps its place |
| `outcome`, `between` | an operation is told once, when it has ended, also when its line stood there under way or was cleared; and stands once in a text made before its end is in |
| `cleared` | Clear and its undo, and how long it is there |
| `filtered`, `days`, `file` | words in any order, the time, a whole list; the day over a row; the text, the first line and the name of a file |
| `problems`, `threads`, `handlers` | what a problem offers and its line; lines from other threads; handlers that end the log |

[`main.cpp`](main.cpp) has a session and a device in a thread of its own:

| Scenario | It holds |
| --- | --- |
| `life`, `lost` | one line for a connection and one for its end; a loss that is tried again keeps its reason, whatever the number of attempts |
| `writes`, `calls` | every end of a write and of a call in words, and what the device holds after a refusal |
| `ran-there`, `not-done` | "refused" is said only of what the device did not do: what ran and failed, and what may have run, are said so, by the elements, Details, a Watchlist row and a Batch |
| `ranges` | watched values past their range go with the device, and nobody says they were put right |
| `missing`, `providers` | what the device lacks; two providers of one session |
| `batch` | a run of the Batch: one line as bad as its worst item, every item in its list, the time it took, and its end when the connection ends under it |
| `batch-gone` | the provider deleted by who hears that its Batch begins |
| `shared` | a session over a program's own connection writes into the program's log what its elements do, and nothing twice |
| `own`, `problem`, `goodbye` | what a program says itself; a problem of its own, its link and its end; the log written as the program ends |
| `slips` | what is written wrongly is said with its file and line, and does nothing by itself |
| `worst`, `ended` | handlers of the log that end the session, and of a problem that end it or its log, at every moment |

[`panels.cpp`](panels.cpp) has the panels in windows: what two people tried who had never seen them (`filter`, `find`, `folded`,
`clearing`, `follow`), the keys, the file, *Go to*, the problems and their button, `widths` from 240 to 1,600 px and down to
160 px high, `plain` in a light window of Qt's wizard, `foreign` in another style than the library's, `spoken` for a screen reader, `program` with a device
behind it, and `load`: what a thousand lines a second cost with the panel open. `TELEMETRY_SHOTS=<folder>` keeps their pictures.
