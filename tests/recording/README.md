# Recordings

[`run.py`](run.py) builds the store's and the reader's checks against the installed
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
