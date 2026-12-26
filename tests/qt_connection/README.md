# Installed native Qt connection qualification

Run `run.py` with external `--sdk-prefix`, `--ux-prefix`, `--qt-prefix` and a fresh
`--build-dir`. Both prefixes must have their optional `qt_connection` components.
The fixture imports the installed Session/carrier/presentation archives. Only the
maintained demonstration server/Model are compiled from the application; no
InspectorController, copied session driver or private TCP client is compiled.

Two actual QML panels use one Session/FIFO. Tests cover exact U64, independent
providers, sibling invalidation across adapters, FieldWrite/readback, queued and
offered cancellation, prepared/executed uncertainty, one terminal fact, no replay,
same-peer fresh admission, removing accepted panels, factory self-deletion,
reentrant disconnect and deleting Session from model reset. The same shipped
example QML is loaded with zero tolerated warnings.

The Session runs only when it has work (SDK #63), and a provider's Refresh,
Apply, Command, Service and Watchlist row write go straight into its Workbench,
past it: each wakes it (SDK-2b). The first check times each of them over TCP
and requires every one under 100 ms - without the wake each waited for the
Session's 1 s idle heartbeat - and requires that a connected Session with two
bound providers, no Watchlist and no previews publishes no `progressed()` in
half a second, before and after.

The maintained outcome assertions also cover the optional typed attention flags:
confirmed Write/readback and Executed are neutral; Accepted, unknown results and
unconfirmed readback require attention; successful Void is neutral. Terminal
classifications survive disconnect with their historical text. These checks
must not infer severity from an English substring. The reusable QML keeps the
warning-colour fallback when a legacy provider omits the optional properties.

The actual Watchlist row editor opens F32/F64 negative zero with F2 and accepts
it unchanged with Enter: the unchanged draft must not become a device write.
It then types +0 and -0, checking one device write per deliberate change, exact
TCP payload bytes, and the sign bit in each separate confirming readback. These
use test-only scalar Fields; the normal demonstration Descriptor is unchanged.

The central Undo (UR-1) runs over the same TCP session: every Watchlist kind
(`watch.rows`, `watch.format`) is held to `tests/support/UndoKinds.hpp`'s
property - done, undone and redone the same, across a disconnect and across a
device with another descriptor - then steps one after another, rows removed
and put back with no device and found again on reconnect, the words said after
an undo (a partial one, a skipped one), Undo and Redo while the Watchlist
polls, a restore that records nothing, and format choices merging on a clock of
the check's own. Apply, Execute, Call and a Watchlist row's write over the same
session are never steps: each leaves the steps as they were and keeps its words
for the first Ctrl+Z - a row's write names the value as read, to write again -
until a step is taken or the next one recorded. The
Plot from the Watchlist runs in a window with the window's `UndoRouter`: Ctrl+Z
takes the step its notice offers.

The same gate also executes `tests/dynamic_watchlist`: controlled ticks and
completion slots check 65-row chunking, smaller capability budgets, explicit
Individual mode, Stop/drain, stale-source replacement and reentrant model
publication. Native callbacks fill owned slots without model notifications.

`tests/dynamic_batch` adds 239 controlled presentation checks for ordered
duplicate IDs, owned captured request bytes, exact item/request/reply limits,
mutation permission, QueueFull preservation, checked per-item facts, historical
uncertainty, and model-reset/fetchMore reentrant invalidation. Its submission
source is controlled; it is not a claim of native Batch execution. These QtCore
controls run without the Qt Quick texture suppression under sanitizers.

Presentation metadata is also checked over the actual TCP session: two existing
panels and a later panel inherit one adapter's immutable overlay without I/O.
Malformed replacement preserves prior hints; closing and replacing a panel
retains the configured overlay. Disconnect clears values, and a different
Descriptor reusing Field ID 0 does not inherit the old label or unit. Returning
to the matching schema restores hints without automatic reads or mutations.

`--sanitize` verifies ASan/UBSan instrumentation in six installed archives and
uses the existing narrowly named Qt software texture leak exception. A separate
123-byte injected application leak must still fail with exit 86. The runner
builds the standalone example against installed packages, guards source and
installed-input hashes, and writes a receipt. No physical device is touched.

`Drops.cpp` drags from the Device tree onto the panels at any depth of a group tree, and `SeveralPlots.cpp` onto each of
several Plots over one provider, joined to it in every way the panel takes: each draws what falls on it, never the first in
its place. Both send a drag's own events to their window (`Drags.hpp`); nothing reaches the desktop.
