# Recordings

[`run.py`](run.py) builds the store's, the reader's, the size and the reader-against-the-book checks against the installed
component `recording`, with no device and no window:

```sh
python3 -B tests/recording/run.py --build-dir /tmp/recording --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The UX prefix needs `TELEMETRY_UX_BUILD_RECORDING=ON`, Qt its SQLite driver. They
came with the engine from the Telemetry Client (DQ-1e) and hold what they held there.

`StoreCheck.cpp`: exact samples and sessions; a queue that is full says so and stops
rather than dropping; bytes a caller only lent are copied; a write that fails keeps
what was committed; a writer that is blocked, stopped at its start, destroyed while
it works; another writer on the same file, names that leave the folder, a folder
that is a link, a file that is no recording left as it was; values inside a struct.

`HistoryCheck.cpp`: ranges as points and as columns, a number's envelope per
bucket, states by their changes, gaps; a cursor; a file being written; enum names
and units as they were recorded; one reader for many consumers with lanes and
cancelling; a file removed under it; names past Windows' 260 characters.

`SizeCheck.cpp`: what a recording costs on disk. It writes recordings shaped like the
emulator's (`RealisticRecording.hpp`: the measured mixture of batches of 3, 32, 21, 22
and 1 samples with 8, 4, 1 and 2-byte values, and 78-sample ticks) and asserts the
file's bytes, every table and index counted, divided by its samples is at most 50 (it
was 215; the worst case, only batches of 3, is printed). A file of an older format
(versions 1 to 6) is refused in words by the writer and the reader and left as it was.

`ReaderCheck.cpp`: the reader against a straightforward reference over random
recordings (gaps, equal and backward times, a value twice in a batch, pages of a row or
two, few and many gap events); the empty value; the catalogue of a value whose readings
are out of time order; the plans of the statements the reader runs; a file of an older
(6) or newer (8) format in WAL mode, clean and with a `-wal` left behind, refused by the
reader and the writer with the whole folder unchanged; a file without `batch_end`.

`BenchRecording.cpp` (`recording_bench`, built with the checks, run by hand, never by
`run.py`): the write speed (full speed, and in real time with the application's queue,
which must never fill), the file's size and the time of every read the Trend, Follow,
Measure and the exports make, on one generated recording of a million or more samples.
`recording_bench <folder> [samples] [paced seconds] [mixture|three|wide]`; run it once
against each library to compare, on a machine doing nothing else. `BENCH_ONLY=text` runs
the measurements with that text (or one of several, comma-separated) in their name, `BENCH_GAPEVERY=n` makes every n-th frame a gap event, `BENCH_REUSE=1` reads the file a former
run left in the folder.
