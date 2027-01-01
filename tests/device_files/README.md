# Device files

The Device files models and panel against an installed SDK and an installed UX,
over localhost TCP to the SDK's native server. No board.

- **Models** (`main.cpp`; the executable reports the current assertion count):
  - `DeviceFilesModel` builds the tree from the device's own paths, folders with
    their file count and size, format icons and `rws` access, path-based
    selection and the readable subset a download takes.
    Plain file/folder indexes retained across disconnect and repeated rebuilds
    are rejected by every lookup, including roles and flags; old identities
    never alias replacement rows. Foreign-model indexes cannot clear a fresh
    selection. Default invalid root indexes still address the whole tree.
    Direct Stat/selection/codec notifications and host codec callbacks may
    disconnect the session without continuing through retired nodes.
    Table Find also rejects its old result when a direct notification receiver
    clears the query, reloads or filters its source, starts a new Find, or
    deletes the table model before the original call returns.
  - `DeviceFileTransfers` writes files byte for byte through `QSaveFile`, shows
    progress while a 300 KB file is read, and leaves nothing under the real name
    when cancelled.
  - A transfers model destroyed in the middle of a read hands its reader to the
    session, which stays usable.
  - A device that keeps its answer back mid-download: the Session, which runs
    only when it has work, publishes nothing, yet the row is published on the
    model's own 250 ms clock - the rate once it can be trusted, then "waiting
    for the device…" three seconds after the last byte - and, released, the
    file is whole; once nothing runs the row is not published again.
  - Uploads (`DeviceFileTransfers::upload`) to writable files of a device of
    its own, each ending with its `Outcome`: written, saved and read back, the
    record (marked as written) and the open viewer's reference then the new
    bytes; a device changed since it was read writes nothing, then is written
    anyway by `retry(row, true)`; no record, or one of another path, not
    known; a copy outside the device's folder, or one for the protocol's own
    `/telemetry/identity.bin` or `session.bin`, not queued; an index that no
    longer names the path refused; a file without `save()` kept until the
    device restarts; a byte the device keeps its own way counted and recorded
    as the device holds it; the device refusing the content (the record
    kept); another size and a read-only file refused; a small file cancelled
    while checking writes nothing; a 64 KiB write - its check and progress
    seen - cancelled part way (`Partial`, the record forgotten), then written
    whole by `retry(row, true)`.
  - The program's lock (`allowChanges`): at that moment an upload that waits, one
    that still compares and one asked for later write nothing and say why, one
    that is being written goes on to its end, a download goes on, and allowed
    again the same row writes. A connection that ended with the lock says that
    it ended.
  - A 3000-byte file written to a `DeviceServer` with a receive buffer of 512,
    128 and 2048 bytes: pieces of 496, 112 and 1024, as the device announces,
    the file whole and the connection still open; pieces of 1024 for a device
    that announces nothing. It needs an SDK whose device announces its buffers
    (1.0.2 or newer).
  - A device without a descriptor still lists and downloads its files.
  - `localPathFor` keeps hostile device paths inside the chosen folder: `..`,
    backslashes, a drive, a UNC prefix, reserved Windows names, forbidden and
    control characters, trailing dots and spaces, an empty path.
    Transfers refuse distinct discovered paths that alias the same local name.
  - Two names that differ in capitals are one tab where the folder has them as
    one file, and two where it has two (`tests/support/Capitals.hpp` makes such a
    folder on Windows).
    Retry refuses a job from another connection, rather than using its old
    numeric file index against a new catalogue.
  - A device listing 4100 files is cut at 4096, in its order, and says so. With
    the SDK session's event pump this takes under a second (0.6 s here); a
    session that only pumps on its 5 ms timer takes about 40 s.
  - Open in the viewer (`DeviceFileTransfers::openIn` into `OpenFiles`): the tab
    is there before the first byte, reading, and then shows the file; a copy
    that cannot be written leaves the reason in the tab; a cancelled read ends
    its reading.
  - `FileContent` and `OpenFiles`: a CSV with quoted fields as a table with
    numeric columns, text, binary as hex rows, an open quote that is only text,
    a CSV named by the device only, a missing file; the same copy opened twice is
    one row.
  - Closing a file publishes logical retirement and stops its existing Live
    reader before removing the model row. Retirement is idempotent and never
    creates a lazy reader. Closing during an accepted read drains its reply,
    submits no following piece and leaves the shared session usable. Direct
    signal receivers may delete a reader at state/snapshot publication or
    close, shift or destroy the file model during a new read; continuations
    check their owners before accessing them again.
  - The Descriptor and Values trees are lazy: a struct's members and an array's
    elements are made when their row is first opened. A long array opens as
    Eclipse shows one: ranges of 256, `[0 … 255]`, `[256 … 511]`, …, ranges of
    ranges past 65 536, so any element is a few levels down and only the rows on
    the way are made. Find makes the rows that lead to its matches, wherever
    they are; Copy writes what is not opened from the parsed
    descriptor and the shown snapshot, and under Find only what is shown. Both
    stop at a bound and say so: Find as "N+ matches", Copy with a last line;
    Find's rows stay within 100 000; through ranges a match deep in a long
    array costs a few hundred.
    Live marks a Field whose bytes changed, folded or not, and counts it on its
    group's row.
  - Measured (Release, this machine): a descriptor whose 20 endpoints hold
    54 612 member rows each opens in under 1 ms, finds in about 20 ms and copies
    the first 500 000 rows in about 200 ms. A values file of 10 MB (160 Fields of
    16 000 floats, each token under a READ's 65 535 bytes) opens in about 7 ms,
    takes a newer snapshot in about 8 ms, finds in about 100 ms (making about
    2 000 rows through the ranges) and copies in about 230 ms. Find with a filter already on once took 59 s on the descriptor:
    a filtering proxy looks through every made row below a parent for each row
    added there, so the contents clear the filter before they make rows.
  - JSON as a tree: the file's own key order (read from the text; QJsonObject
    would sort it), members made when opened and 256 at a time, Find by name,
    path or value into rows not made, a value copied exactly as the file
    writes it, a broken file's line and column, a byte order mark, a name
    without an extension guessed from its first bytes (a guess that fails, such
    as a log starting `[INFO]`, stays text and says nothing), escapes in keys,
    surrogate pairs and `\/`. A JSON file of 10.5 MB (160 000 small objects)
    opens in about 135 ms and finds a value at its very end in about 290 ms -
    three ranges of 65 536, then one of 256, on the way. An object of many
    keys opens as ranges too, named by their first and last key; a range copied
    as JSON is its members in brackets, as the file writes them.
  - A descriptor that cannot be read says why in the files-only card's words
    (`DescriptorContent::check` and `phrase`): empty, too large, another
    version, ending early at a byte, a fingerprint that does not match its
    content, bytes not laid out as a descriptor at the byte where the header
    shows it, or without a byte past the header - never a status number. In
    the viewer: "This descriptor cannot be read: its fingerprint does not match
    its content, so it was changed after it was built. It is shown as Hex."
    values.bin beside such a copy is read with the context's descriptor of its
    fingerprint (the connected device's), the good one beside it still first;
    with none it says "values.bin cannot be decoded: telemetry/descriptor.bin
    beside it cannot be read."
  - What a project's copy is against the device's bytes as read
    (`DeviceFileTransfers::copyState`), for the question before a read replaces
    it: the same, a byte saved differently, a length changed, a record of
    another path, no record, no copy.
  - A copy's state-line facts (FL-1e, `DeviceBytes::compare`): the same
    answer asked again, compared anew once the copy or a record changes, the
    device's path its record names (`devicePathOf`); on `FileContent` when the
    device's bytes were read, when the copy was saved, how many saved bytes
    differ (an edit not saved left out), `OpenFiles::fileSaved`, a device's
    file known changed until it is read again, the descriptor fingerprints
    of the header, the device's bytes and the connected device, told on
    `contextChanged`.
  - The device's firmware changed (FL-1f), over the session: the device's
    folder found without being made; the project's copy of the descriptor of
    another fingerprint kept as a device version with its record, once for
    each fingerprint, the copy left as it is, nothing for the connected
    device's own or a file that is not a descriptor; a downloaded descriptor
    checked against the one read at connect; the Device tree's `copyDiffers`
    for a copy saved differently, told on `refreshCopies()`.
  - A file the host keeps read-only (`OpenFiles::setReadOnlyLookup`,
    `FileContent::readOnlyReason`): its reason, editing and overwriting
    refused; a broken copy put back to the device's bytes by Restore and saved,
    after which it reads; another device path, and the same bytes from disk,
    editable; a path that becomes read-only ends editing.
  - The read-many and batch capability records (TRM1, TBM1), written by the
    SDK's own `writeCapability`: every field in words, the descriptor they
    bind to (the connected device's, or another in the warning colour), their
    regions, and a version this program does not read left as hex.
  - Editing a file's bytes (`FileContent`): off until asked; overwritten, never
    resized; the bytes that differ from the copy on disk counted (one written
    back to its value is not); one step to undo for what was typed in one go,
    undone and redone with editing off too; several places as one step
    (Replace all), the view told once; the device's layer (`DeviceBytes`):
    the bytes as read kept in the device's folder and found from the copy
    alone, a copy outside it refused, the count of bytes that differ through
    edits, a save and a read from disk, Restore as one step undone and
    redone, Discard recounting, a record that no longer checks or is another
    device path's taken as not known, forget; a file read for the viewer
    leaving its record in the device's folder the host names, a plain
    download over it removing it, a folder that does not hold the copy
    keeping none and saying why in the row;
    Save through a temporary file, the text, table and codec read again; a copy
    elsewhere; Discard; Reload dropping the edits; `OpenFiles` naming what is
    not saved, saving or discarding it all.
  - The file's own history (UR-1): every edit kind held to
    `tests/support/UndoKinds.hpp` - done, undone and redone the same, across
    a disconnect and a device with another descriptor; the steps' words with
    the file's name ("Overwrite 2 bytes in values.bin"); typing merged where
    it stopped within two seconds, apart after a pause, elsewhere and after a
    save; no step left after Discard or Reload. The hex grid answers no Ctrl+Z
    or Ctrl+Y of its own - the window's `UndoRouter` does (UX-B) - and while
    the host writes the copy to the device (`writing`) the steps wait, in
    words.
- The checks wait on the event loop as a program does, never with a sleep: on
  Windows a 1 ms sleep costs a whole timer quantum (about 15.6 ms) per pass, and
  made the list above measure the loop instead of the session.
- **Panel** (`panel.cpp` with `Panel.qml`, off screen; reports its assertion count). It calls
  `telemetry::ux::registerQmlTypes()` first, as a host does. It checks the hex grid
  (`HexView`) on its own:
  - **Layout:** 32, 16 or 8 bytes a row by width, the text column dropped first.
  - **Keys:** arrows, Shift to extend, Home, Ctrl+End, Ctrl+A, Esc; Tab from hex to
    text and then out.
  - **Status and copy:** the status and accessible text; Copy as in every form, with
    the 1 MiB limit and its notice; the clipboard.
  - **Go to** in every form (`0x20`, `40h`, `100`, `+0x10`, `-16`, `end-16`,
    `end`) and its refusals; **Select block** by length and by end.
  - **Find** as hex, text, integer and float, in both byte orders: the match
    selected, next and previous going round once and saying so, the count and the
    match's place, the refusals.
  - **The inspector** at `E8 03`: little-endian and big-endian, signed and
    unsigned, bits, `time_t`, `—` past the end.
  - **Regions:** a codec's region named in the status.
  - **The context menu** requested by the Menu key and Shift+F10.
  - **An empty file.**
  - **Editing:** nothing until Edit; two hex digits write a byte, the first the
    high one, a letter in the text column one; typing writes in place without
    copying the file; one Ctrl+Z per run of typing, Ctrl+Y; saved to disk.
  - **Next and Previous difference** (F8, Shift+F8): each run of edited bytes
    selected in turn, from inside a run the next one, from the end the one
    before, a run of one byte passed by the next press; past the last, before
    the first and with nothing changed, said in words. From a host's menu
    (`FileViewer`): Next difference to a byte other than the device's, in Hex;
    Find opening the table's own; Go to offered in Hex and not in a table.
  - **Paste over the bytes:** hex in the hex column, UTF-8 in the text column,
    never past a selection or the file's end, each message, bad hex refused,
    one step to undo each; **Replace:** a first press finds, the next writes
    over and finds on - a one-byte match too - Replace all as one step, the
    hex kind, another length, the same bytes and no Edit refused; each
    outcome (done, partial, refused) given apart from its words.
  - **The pictograms** (`ToolIcon`): each name draws, undo's arrow on the left
    and redo's on the right; an unknown name draws nothing.
  - **A read-only file** in the viewer: Edit off with the reason in its tooltip,
    editing refused however asked, the state line saying Read-only; a copy its
    codec cannot read shows the reason, then Restore the device's version
    (which opens its question) and Read again from the device while the host
    can read it.
  - **A pictogram that cannot act** (`IconToolButton.disabledReason`): its
    reason in brackets after its name in the tooltip, which shows on hover while
    it is disabled, and as its accessible description; enabled, the name and
    the shortcut only.

  - **Selecting in Text** (`TextPane`), by mouse and key events through a window,
    each held to the exact clipboard text: a drag over lines down and up, past
    the bottom, top and side edges (faster the further), Shift+click, double and
    triple click with their drags, the line numbers, the caret's keys, a
    surrogate pair and a combining mark as one step, tabs, an empty line's mark,
    a line longer than shown, wrapped lines, the current line's tint, and the
    selection kept over a hidden tab and dropped with new text.

  The panel itself:
  - the not-connected words, the tree once connected, the column headings;
  - the Download button and the marked line following the marks;
  - `downloadRequested` carrying the selection;
  - a transfer row ending with `Saved`, and its Show in folder giving the host
    the local file;
  - a download that was cancelled has Retry, and one that cannot be written: `! Could not write …` with Retry, which
    saves it in the same row once the obstacle is gone; Clear finished;
  - the current row highlighted, and Enter folding and unfolding a folder;
  - the viewer's editing pictograms, named with the file: Edit shows the bytes
    and starts editing, pressed again it stops; Save waits for an edit;
  - Ctrl+S on the tree is Download even beside a window's own Ctrl+S (a host's
    Save), typed through the window as a key is;
  - the viewer's state line (FL-1e): the same as the device's and when it was
    read, "· not connected", saved in the project with a byte that differs (the
    info colour; an edit not saved leaves it), the device's file changed (the
    warning colour), written and read back the same or different, not known,
    read-only with the host's words, none for a file from disk; the path and
    the times on hover; a change announced to a screen reader, caught through
    `QAccessible`'s update handler; the `⋯` menu's Read again from the device
    and Save a copy as…;
  - a descriptor that is not the connected device's (FL-1f): the banner with
    both fingerprints' first digits and Read again from the device, gone once
    the connected device's fingerprint is the file's;
  - the Device tree's `≠` after a file whose copy in `copyFolder` is saved
    differently from the device's bytes as read, its words on hover and in the
    row's spoken name, gone once the copy is the device's again;
  - not one QML warning (only the offscreen platform's font notice is set aside).

```sh
python3 -B tests/device_files/run.py --build-dir /external/device-files \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK must provide the files API: telemetry-sdk F-1 (Resource requests on the
client queue, the files client and the files-only connection).
