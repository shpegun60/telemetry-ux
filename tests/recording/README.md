# Recordings

[`run.py`](run.py) builds the store's, the reader's, the size, the reader-against-the-book, the tables' and the ends' checks against the installed
component `recording`, with no device and no window:

```sh
python3 -B tests/recording/run.py --build-dir /tmp/recording --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The UX prefix needs `TELEMETRY_UX_BUILD_RECORDING=ON`, Qt its SQLite driver. They
came with the engine from the Telemetry Client (DQ-1e) and hold what they held there.

`StoreCheck.cpp`: exact samples and sessions; a queue that is full says so and stops
rather than dropping; bytes a caller only lent are copied; a write that fails keeps
what was committed; a pause of the disk ridden out - a second connection holds the file
while requests come at 1,000 a second until 3,000 are taken, and at 32 a second for
2.5 s, the owner is told how long the file is held, and every request is in the file afterwards; what waited written in few
transactions, told by the bytes that reach the `-wal` file and not by a clock; the
longest description of a list waiting beside 5,000 requests; nine sessions of one run,
of which the last four take frames; the names of enums weighed with their allocations; a file held for longer than it is waited for, which ends the recording in SQLite's
words; a writer that is blocked, stopped at its start, destroyed while
it works or while it waits; a run that is in the file going on by another store, one session more with
its reason, and none of the same name with another start or of another device; another writer on the same file, names that leave the folder, a folder
that is a link, a file that is no recording left as it was; values inside a struct.

`HistoryCheck.cpp`: ranges as points and as columns, a number's envelope per
bucket, states by their changes, gaps; a cursor; a file being written; enum names
and units as they were recorded; a full Watchlist, 8,192 values under paths of 201
characters, written as one session and read back by the catalogue, whole; every run and
session listed however few values the catalogue may bring, one session's values by
themselves, a path in every run, and the bounds of each; one reader for many consumers with lanes and
cancelling; a file removed under it; names past Windows' 260 characters.

`EndsCheck.cpp`: a program that calls `exit()` in the first moments of a recording, or of reading one, ends. SQLite's
driver is in the program before the thread that uses it begins, and that thread has ended before the statics have gone:
both are asked for certain. And 120 such programs end, one that stands by the handle that the check has of it. On Windows
one writer in a hundred and one reader in thirty stood.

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

`TableCheck.cpp`: a table of every reading (`HistoryReader::write`) beside what plain statements find in the file, row by
row: values of every kind, a number read back as the bits it was recorded with, states by their names, reads that failed, two
requests that ended in one moment, a run with a break, a part of it, every run, a run beside another, one that is still written;
nothing is left, and what was there stays, when there is nothing to write, no such run, no such folder, or it is cancelled, but
for one that was written already. Then a long one, 150,000 rows (`TELEMETRY_TABLE_ROWS` for another length; ten million were
written once by hand): the thread that asked goes on, others are answered in between, and memory does not grow with the length.

`BenchRecording.cpp` (`recording_bench`, built with the checks, run by hand, never by
`run.py`): the write speed (full speed, and in real time with the application's queue,
which must never fill), the file's size and the time of every read the Trend, Follow,
Measure and the exports make, on one generated recording of a million or more samples.
`recording_bench <folder> [samples] [paced seconds] [mixture|three|wide]`; run it once
against each library to compare, on a machine doing nothing else. `BENCH_ONLY=text` runs
the measurements with that text (or one of several, comma-separated) in their name, `BENCH_GAPEVERY=n` makes every n-th frame a gap event, `BENCH_REUSE=1` reads the file a former
run left in the folder.
