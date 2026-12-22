# Generator source provenance

The QML emitters and the `telemetry-ux-codegen` package described here were
removed in November 2026 with the Static GUI ([the last section](#everything-old-out-the-static-gui-flat-fixtures-v30-and-the-old-path-grammar-r4-november-2026)).
This record stays as history.

The QML emitters were moved from `shpegun60/telemetry`, revision
`4d7afbb48476b5e73c179105f89d6f639bd7bf9c`, directory
`tools/telemetry_codegen/generators`, into `python/telemetry_ux_codegen`.
The original copyright and MIT license are retained.

| Original file | Original Git blob |
| --- | --- |
| `qml.py` | `56ebb57bab3641502d70fe69dc1d5e2bf3a52631` |
| `qml_client.py` | `fc97a7b961cbc8a57ad881a7d7fde4027af6f255` |
| `qml_js.py` | `be353918f9bef717038f4e4c473e79b96ba13dca` |
| `qml_macros.py` | `0e40ba0df649542401781aba47cca67c41aa6e56` |
| `qml_rpc.py` | `0bc06f441c8830d1e585230d51a6b41736c124de` |
| `qml_values.py` | `5b89505bf40dbe7111c2c9d8fdd74cd957776971` |

The initial move changes private SDK helper imports into imports from the
versioned public `emitter_api`. It does not rewrite generated Qt classes,
conversion rules, pending bookkeeping, RPC integration or wire formats.
There is one QML emitter implementation. Parsing, SDK generation and guarded
publication remain owned by the SDK.

The SDK and UX are separate repositories and packages. Matching exact
development versions and emitter API/IR versions are checked at generation.
Installed consumers must not depend on a sibling checkout or a source fallback.

## Inspector application

The single Inspector application and its QML/TCP suites move from SDK revision
`3a66a10f7742ac6ddaaef0f181a09bfc71b7d82e` to `examples/inspector` and the two
matching `tests` directories here. The old SDK implementation is removed by its
coordinated migration PR; no forwarding application or second controller is
retained. The executable name, QML URI and operation/lifecycle behavior remain
unchanged. Only the former disabled-UART diagnostic changes to name the installed
transport component.

The maintained Inspector now lives under `examples/inspector`, alongside the
other optional consumers of the UX libraries. Root library builds leave it
disabled unless `TELEMETRY_UX_BUILD_INSPECTOR=ON`; configuring its own CMake
project or running its Windows packager still builds the same example.

The normal application consumes an installed SDK. QML/TCP tests record the
actual installed headers/libraries and SDK metadata separately from their UX
sources. SDK-side serial GUI tests remain an explicit cross-repository gate
because their PTY peer uses the actual NUCLEO firmware Protocol and private
COBS profile. Those firmware fixtures are not copied into UX or required by a
normal application build. Historical hardware receipts retain their original
paths, revisions and bytes; this move makes no new physical-board claim.

## Reusable QML view

`lib/qml/Telemetry/UX/Configurator.qml` extracts the Inspector's existing endpoint,
value, editor, Service response and Watchlist presentation. The application keeps
its connection controls and supplies the same controller explicitly. Both hosts
use the same view; no second client, queue, snapshot store or schema engine is
introduced. Existing object names and user action routing are preserved.

The static `TelemetryUX::configurator` package installs the QML view, public Qt
dependencies and native resource objects. Its independent package gate hides the
producer source/build tree, relocates the prefix and loads the view from a plain
Qt host with a user-owned provider. This verifies view packaging, not generated
typed-client integration or new physical hardware behavior.

The Widgets playground and other example UI consumers have separate migration
gates. This view extraction does not claim those later migrations are complete.

## Browser presentation and starter

The browser provider and renderer are UX-owned ES modules. Static mode imports
the generated JavaScript SDK and structural metadata; dynamic mode uses the
SDK's admitted DynamicClient and validated runtime schema. Both supply one
presentation contract to the same renderer, retaining the host's existing
client, FIFO and transport ownership. No Descriptor parser, payload codec or
retry engine is copied into UX.

The optional `generate_web_starter` extension uses the same frozen SDK schema
and guarded CLI publication as the QML emitters. It generates three thin entry
files, not another form implementation. Installed-package browser tests exercise
both actual clients against a persistent native Model and Encoded dispatcher;
they do not establish a physical-device, Ethernet or firmware HTTP port.

## Generated QML example and qualification

The generated-QObject example and its QML qualification suite originate in SDK
revision `6e15220b1271139b3f1996a16d385c660f856f45`, directories
`examples/codegen_qml` and `tests/codegen_qml`. Their new application-owned
`examples/codegen_qml/fixture` retains the demo DTOs and endpoint definitions from
the SDK's codegen and structured-client fixtures, with the original MIT notices.
The SDK's headless fixtures and codec tests remain SDK-owned.

The example and tests link installed SDK targets rather than compiling SDK
implementation files. Generation uses matching installed core and UX packages;
the test-only Descriptor builders are fixtures, not another runtime parser.
Encoded and RPC modes keep their existing generated client adapter and one FIFO.
This ownership move changes build and test inputs, not transport, generated API
semantics or wire formats. Removal of the former SDK presentation copies follows
qualification of this separate UX consumer.

## Structured payload-file tools

The former SDK `examples/structured_client` browser page and HTTP helper now
belong to UX, together with their browser interaction checks. They originate in
SDK `6e15220b1271139b3f1996a16d385c660f856f45`. The application-owned DTOs and
native producer retain their MIT notices; portable SDK runtime and headless
codec/native interoperability tests remain SDK-owned.

The browser imports the installed `telemetry-sdk/runtime` export. The native
helper links installed `core` and `resource_adapter` targets. The localhost
adapter serves a fixed set of UI/runtime/fixture routes without exposing either
source checkout. Its existing one-process-per-call demonstration contract and
manual payload-file workflow are preserved; this tool does not create a second
SDK client or replace the standard Configurator. SDK presentation-copy cleanup
follows qualification of the installed UX consumer.

## Standard HTML element

`defineConfiguratorElement()` optionally registers `<telemetry-configurator>`.
It delegates to the existing `mountConfigurator` renderer and accepts the same
host-supplied provider. The element introduces no other form implementation,
client, transport, polling timer or execution queue. Registration is explicit;
importing the package does not require a DOM or modify a custom-element registry.
Connection, removal and provider replacement manage only the view subscription.

## Opt-in typed QML Configurator

`--ux-starter qml` requires explicit `qml` and structural metadata and adds a
small generated `ConfiguratorBinding.hpp`. It enables the C++ wire-preserving
codec helper and generated raw-cache hooks only for this profile. Existing
ordinary QML, C++, JS/TS and web-starter profiles retain their defaults.

The installed Qt package exports `TelemetryUX::static_configurator` in addition
to its existing provider-neutral view. It borrows the application's generated
API; the existing dynamic Inspector remains a separate provider of that same
view. The static provider supports an explicit Individual FieldRead Watchlist
through the same generated API/FIFO. It exposes no ReadMany capability. Hosts
can hide polling controls with `watchlistVisible: false`.

## Shared headless WebSocket carrier

The borrowed WebSocket carrier now lives in the SDK under
`telemetry-sdk/transports/websocket/carrier`. Existing
`telemetry-ux/transports/websocket` imports re-export that implementation and its
types. Upgrade the pinned SDK/UX pair together; a previous development tarball
with the same `0.1.0` label may not have the new export. Browser import maps and
deployed assets must include the SDK carrier module. The reference demo and
assets exporter do so without pulling in the optional owned Session coordinator.
There is no change to borrowed socket ownership, frame handling or execution.

## Qt 6.12 and the compact type scale (November 2026)

Hosts of the `Telemetry.UX` module see these changes. The package still says
`0.1.0`; take the SDK/UX pair together.

**Qt 6.12 LTS is required.** CMake must be 3.25 or newer.

**Resource prefix.** The module now sits under the standard `/qt/qml` prefix. A
host that loads a file by URL must write `qrc:/qt/qml/Telemetry/UX/...` where it
wrote `qrc:/qt-project.org/imports/Telemetry/UX/...`. A codec that reuses a UX
view is one such host. Importing the module by name is unchanged.

**Sizes follow the body.**
- `Type` derives every size from `body` in pixels: rows, controls, chips,
  icons, the check box and the room. `body` is the application font, at least
  10 pt.
- To zoom, assign `Type.body`.
- Do not assign the size tokens themselves: an assigned token stops following
  the zoom.

**EndpointPanel.**
- With nothing selected it shows one line, and no heading or actions.
- `framed: false` drops the card.
- The footnote below the values is gone. Refresh's tooltip and a caption note
  for a draft, a Command or a Service carry its text.

**DeviceFilesPanel.**
- The transfer list moved into `DeviceTransfersPanel`. It is shown under the
  files while `transfersShown` is true, which is the default, and is not made
  at all otherwise.
- `deviceFilesActions` and `deviceFilesMarked` are gone. The count and the
  marked size are in `deviceFilesSummary`.
- `deviceFilesDownload` and `deviceFilesRefresh` are icon buttons now. Their
  `text` is the action's name, which shows as the tooltip.

**The Device tree.** The box at the start of a row is `RowCheckBox`, shared
with Device files. Its tooltip opens after 700 ms.

**Generated QML API on Qt 6.12.** Qt reads a JavaScript argument's getters
while it converts the argument.
- A getter that throws: the generated method still runs and refuses the
  incomplete value as `Validation`, and the exception then reaches the QML
  caller. No request leaves.
- A getter that changes the session: it runs before the method looks. The
  refusal is `Schema` instead of `Validation`, and again nothing is sent.

## Watchlist keys (S3-A, November 2026)

The Watchlist holds values inside struct and array Fields. C++ consumers of the
installed headers see these source changes; QML and the provider's invokables
only gain members.

| Before | Now |
| --- | --- |
| `WatchlistModel::Removed{row, id, name}` | `Removed{row, entry}`, `entry` a `WatchEntry` (`key`, `name`, `member`, `type`, write scope) |
| `WatchlistModel::removeIds(QSet<quint32>)`, `DynamicWatchlist::removeMany(QSet<quint32>)` | take `QSet<WatchKey>`; a whole Field's key is its id |
| `DynamicWatchlist::held() -> QSet<quint32>` | `QSet<WatchKey>` |
| `DynamicWatchlist::holdable(ids) -> std::optional<QSet<quint32>>` | `std::optional<QHash<quint32, WatchHolding>>`: `{aggregate, leaves}` per Field |
| `setWritable(std::function<bool(quint32)>)` | `std::function<bool(WatchKey)>`; `setWriteRefusal` added |
| `WatchCoverage::Holdable{key, name}`, `build(model, holdableOf)` | adds `leaves` and `aggregate`; `build` takes an optional descend predicate |
| `WatchFrameRow`, `WatchlistCompletion::Row` | gain `leaf`, last, so positional initialisers keep their meaning |

New: `WatchKey.hpp`, `WatchLeaves.hpp`, `WatchlistSource::readMembers`,
`WatchlistCompletion::members`, `DynamicWatchlist::addEntries`, `entries`,
`resolve`, `binding`, `leaf`, `readsMembers`; `EndpointModel` roles `path`,
`watchLeafFirst`, `watchLeafCount`, `watchLeafKind` and `pathOf`;
`WatchlistModel` roles `watchKey`, `member`, `writeScope`, `writeRefusal`.
A FieldRead `WatchFrame` may now hold up to 32 values of one Field.

The Watchlist's rows in the row family's columns (WL-2a) add only the
`WatchlistModel` roles `leafStart` and `access`; a host's own Watchlist model
without them shows the whole name in one colour and no rw column.

## The Watchlist as a list or a tree (WL-2b, November 2026)

The Watchlist panel shows the provider's `watchRows` (`WatchRows.hpp`, new in
the base target) instead of `watchlist`, and its rows' `index` is no longer
the `watchlist` row: the panel passes `sourceRow` to `removeWatch` and
`writeWatch`, so a provider's calls keep their meaning. Both providers gain
`watchRows`; Dynamic gains `removeWatchRows`. A host's own provider without
`watchRows` keeps the list it had, without the List | Tree switch. A host
test that finds a Watchlist row by `index` finds it in the order shown: in
the list as added, the same as before.

The panel's row is a `FocusScope` (it was an `Item`), so an open editor keeps
the focus when the list gives the row the focus again.

## Typed paths and the "+" row (WL-4b, November 2026)

Additive only. `WatchLeaves` gains `range`, `children` and `typeText`;
`DynamicWatchlist` gains `resolvePath` and `pathCandidates`; the Dynamic
provider gains `checkWatchPath`, `watchPathCandidates` and `addWatchPaths`.
`WatchAddRow.qml` is new in the QML module. With a provider that has the three
invokables the Watchlist's list is as tall as its rows, the "+" row right under
the last one; without them it fills its room as before.

## Rows for paths a device lacks; the Watchlist kept across a disconnect (WL-4c, November 2026)

One change of behaviour. `DynamicWatchlist::retire(true)`, and so a disconnect
or a source replaced, no longer empties the Watchlist: every row stays with its
path and its last value (as it was shown, in its format), status `Stale`, or no
status if it was never read - with no device a row says nothing of devices.
Such a row has an unresolved key (`watch_key::unresolved`, bit 52 set, never a
real key): it is never read, written or recorded, has no access mark, type or
editor, and `held()` leaves it out. Code that reads `WatchlistModel::key(row)`
skips `watch_key::isUnresolved` keys; the low word of one is not an endpoint
id. When a device attaches, every such row is found again by its path, in
place: a struct kept whole becomes its values, minus those a row above already
names, or claims none of them when they do not fit in the 1024 rows. A path the
device lacks stays a row with status `Missing` ("Not on device" in the panel);
one on it that names nothing to watch (a Command, a name two Fields share, no
room) has status `Unwatchable` ("Can't watch"), the reason in `writeRefusal`.
Both map to the new `WatchStatus::Missing` (5). A host test that expected
`count() == 0` after a retire now finds the rows; `clear()` still empties, and
removing rows needs no device any more. `WatchRows` places a row again when its
key changes in place (a dataChanged with no roles listed), so the tree keeps
descriptor order through a disconnect.

`addWatchBindings` keeps a binding this device has no value for as such a row
too (once; `added` counts values, `missing` gives the positions, and a binding
with no group is reported and kept nowhere, since it could not be saved back).

Additive: `watch_key::unresolved` and `isUnresolved`; `WatchlistModel`
`unbindAll`, `rebindRow`, `markMissing`, `isUnbound`, `hasBound`;
`DynamicWatchlist` `missingEntry`, `unboundRow`, `rebindRows`, `readable`; the
Dynamic provider's `watchReadable` property and `restoreWatchBindings(bindings)`
- a saved Watchlist back in its order as one change, refused before anything
is cleared when it could not be done. `addWatchPaths` keeps a path the device
lacks as a row too (`added` counts values only; `missing` names the kept paths,
and a path kept already counts in `already`), and `checkWatchPath` says
`missing` with Enter allowed; Enter on a half-typed path the suggestions go on
from takes the first suggestion instead. `watchBindings` answers without a
device as well, from the rows' paths. With only such rows Start and Read once
are off, and the status says there is nothing on this device to read.

## Adding to the Batch by name or path (BA-1, November 2026)

`WatchAddRow.qml` is now a thin adapter over `PathAddRow.qml`, a "+" row any
panel gives its own words and rules; its names, signals and behaviour are
unchanged. `BatchAddRow.qml` is the Batch's, under the Batch's list in
`BatchPanel.qml` when the provider has the calls below.

Additive: `EndpointModel::endpointList()` (every endpoint as an
`EndpointEntry`, in the tree's order) and `endpointIndex(category, id)`;
`DynamicBatch::refusal(rows)` (`Refusal`: None, Busy, Session, Previous,
Permission, Items, Bytes), `add(std::vector<BatchRow>)` - all rows in one
change or none - and `itemLimit()`; the Dynamic provider's `checkBatchPath`,
`batchPathCandidates`, `addBatchPaths` and `selectBatchPath`. One change of
behaviour: `DynamicBatch::canAdd(row)` is now `refusal` of that row alone, so
a Batch that still holds items of an earlier connection, which are never sent
again, takes no new item until it is cleared.

## The Watchlist's number format (WL-3, November 2026)

`WatchlistModel` gains the roles `shownText` and `format`, `setFormat`,
`setRowFormat`, `pathFormats`, `setPathFormats` (at most `formatLimit` paths)
and `valueType`; a row's own format is kept by path, so `WatchEntry` is
unchanged. `WatchFormat.hpp` is new in the dynamic
target. The panel shows `shownText` where a row has it, else `text`; `text`
itself is unchanged, so recordings and Trend read what they read before.
`DynamicConfiguratorProvider::writeWatch` now accepts `0x…` and writes its
exact bits, or refuses in words (a digit past the type's width, a NaN whose
payload a write cannot keep); any other text is taken as before.

WL-3b adds `watch_format::encode(text, type)`, which returns the bits a typed
value would write or the reason it cannot (out of range with the type's
bounds, not a number, a sign or exponent the type does not take), and
`watch_format::range(type)`. `DynamicConfiguratorProvider::watchEditPreview(row,
text)` returns `{preview, error}` for the row being edited: the panel shows
`= 0x40000000` under the field while the text is a value, the reason in place
of it while it is not, and Write stays off until it is.

*Reset number formats to Original* - in the "…" menu, a row's *Number
format* menu and the narrow format menu - calls the new
`DynamicConfiguratorProvider::resetWatchFormats()`: the Watchlist's format
back to Original and every row's own cleared, those kept for paths not
watched now included, as one change in the provider's undo slot, which
`undoWatch()` takes back while no format has changed since (from any
panel, or a project loaded). `watchFormatsDiffer()` says whether anything
is shown other than as Original, for the items' enabled state.
`watchRevision()` now also moves with every format change. In the panel,
the notice line goes, Undo with it, once the revision moves, as the
Device tree's does, and Ctrl+Z works from anywhere in the panel but a text
field. A provider without `resetWatchFormats` does not get the items.

## Several Watchlist rows selected (WL-2c, November 2026)

`WatchRows` keeps a selection by path: `selectedCount`, the `selected` role,
`select(row, toggle)`, `selectRange(row, add)`, `selectAll()`,
`clearSelection()`, `anchorRow()`, `selectedRows()`, `selectedSourceRows()`
(every value at and under the selected rows, once, in the order shown) and
`selectedLines(paths)`. A row that goes, or that a fold hides, leaves the
selection; folds that hide all of it select the nodes they fold.
`beginChanges()`/`endChanges()` (and `WatchRows::Changes`) hold the rows while
one call changes many source rows and bring them up to date once; in between
the rows answer nothing. The dynamic provider holds them around its bulk
changes, a reconnect and a project's Watchlist put back.

`DynamicConfiguratorProvider::chooseWatchFormat(format)` is the Watchlist's
format as the panel's user chooses it, one change `undoWatch()` takes back;
the `watchFormat` property stays a project's or host's, with no Undo of its
own. `setWatchRowFormat` is one undoable change for all the rows given.

In the panel the keys move and select (Shift extends, Ctrl moves the cursor
alone, Ctrl+Space, Ctrl+A, Escape), clicks select with Ctrl and Shift, and
Delete, Ctrl+C and Number format act on the selection when the current row
is in a selection of two or more. Removing several values with no Undo to
bring them back (no device, or a provider without `removeWatchRows`) asks
first. A provider without `WatchRows` keeps the one current row.

The list sorts by name from the Name header or *Sort by name* in the "…"
menu: `WatchRows::setSorted` now moves the rows into place instead of
resetting them, so a row being edited keeps its delegate. The tree keeps the
device's order. A node's name shows a tooltip with its path, type and the
values watched; × names what it removes; rows tell a screen reader what a
member or element belongs to and whether a node is expandable and expanded
(Qt 6.12's `Accessible.expandable`/`expanded`), and the selection's size is
announced once it settles.

## A mark for rows in a format of their own (WL-3c, November 2026)

`DynamicConfiguratorProvider::watchOwnFormatCount` counts the watched rows
shown in a format of their own other than the Watchlist's, counted once per
change of the formats or the rows; the reset's notice counts the same rows. The
panel shows it as a small mark before the format control in both its shapes
("● 3"), whose press shows every value as Original (with Undo). Where a
provider has the count the mark is always in the row, only clear and out of
reach while it counts nothing, so its coming and going moves nothing. Past
`WatchlistModel::formatLimit`, the formats of paths not watched now give way
oldest first (by when each was set), no longer in hash order; formats put back
together (`setPathFormats`, an Undo) keep when each held path was set, and the
paths new to the map count as set in path order.

## The read plan on its own (WL-6, November 2026)

`ReadPortions.hpp` (installed with the dynamic configurator) holds the plan
the Watchlist builds at the start of each cycle: `read_portions::plan` takes the
watched keys in row order and what the source can do, and returns the portions
(ReadMany of whole scalars within the advertised budgets, one member read per
struct or array Field, one FieldRead each in Individual mode) with a failure
code where it stops; the Watchlist puts the code in the words it always used.
Nothing it sends changed. The Device tree's previews (PV-2) are to plan with
it next.

## Struct Fields read in one Batch (WL-6, November 2026)

Where the device has Batch, the Watchlist reads the values it watches in two
or more struct or array Fields with one Batch of FieldReads instead of one
read each, within the Batch's item, request (and the host's 4096-byte buffer)
and reply budgets; a Field too large for any Batch, of unknown size, or left
alone stays a read of its own, and Individual mode reads each on its own as
before. `WatchlistSource` gains `batchCapability`, `valueBytes` and
`readBatch` (all optional; the Qt connection binding supplies them), and
`WatchlistCompletion` gains `parts`. Each Field of a Batch is published as
frames of its own with `WatchOperation::Batch` (new, 3) and that item's own
outcome, so **a frame observer that tells FieldRead from ReadMany must accept
Batch** - a recorder storing the operation in particular. A refused Field
shows why in its rows and the cycle goes on; a Batch that failed as a whole
stops the Watchlist as any failed read does. A written struct of a Batch is
read again on its own.

## The Watchlist says its pace (WL-6, November 2026)

`DynamicConfiguratorProvider::watchPace` (from `DynamicWatchlist::pace()`)
says how polling keeps up with its interval: what the last cycle read and with
which exchanges, its time, the median of the last five cycles and periods, the
ticks skipped, and the period polling achieves - a whole number of intervals,
since a tick due while a cycle runs is skipped. From the first completed cycle
the Watchlist panel shows a line in place of the status ("A cycle of 65 values
takes 410 ms"; behind, "Every 2 s, not 1 s: a cycle of 65 values takes 1.2 s"),
with the exchanges in its tooltip, and says falling behind and catching up to a
screen reader. **The line shows even where a host sets `statusShown: false`**,
since it corrects the interval the toolbar shows; a wait, a failure or a stop
still shows only with the status. A host that shows the polling period
elsewhere should take `watchPace.achievedPeriodMs`. A Read once ends with
"65 values read in 150 ms".

## Device tree previews in one snapshot a cycle (PV-2, November 2026)

`EndpointPreviews` no longer reads one Field every 500 ms. A cycle reads every
Field in view in as few requests as the device allows - scalars by ReadMany,
structs, arrays and scalars without ReadMany whole in a Batch of FieldReads, a
FieldRead each without either - one request at a time while the Session is
idle, and the values land together when the last reply is in. The next cycle
starts an interval after the last landed (`interval()`, `setInterval()`: 2 s by
default, 1 to 10 s); `readNow()`, or a Field in view without a value, reads
sooner but never within 500 ms of the last cycle; a value is stale after three
intervals, at least 5 s, and a failed read keeps the last value, stale, with its
reason. `EndpointPreviewSource` gains the optional `readMany`, `readBatch` and
their budgets (the Qt connection binding supplies them), and `read_portions`
gains `wholeReads`. `refreshMs` and `spacingMs` are gone.

The Device tree's "Preview values" check box is now a menu button, "Values:
off" or "Values: every 2 s", offering Off, Every 1 s, Every 2 s, Every 5 s and
Read now. `EndpointTreePanel.previewValues` still turns previews on and off;
`previewIntervalMs` (2000 by default) is new, and a host saves both with its
project. The provider gains `previewIntervalMs` (one value for every tree on a
connection) and `readPreviewsNow()`.

## The Watchlist's row editor says more (WL-5, November 2026)

While a row is edited and the Watchlist polls, the live reading stands beside
the name ("Now 1.48"; a failing read its status word, in the warning colour).
`DynamicConfiguratorProvider::watchWriteKind` says what the last write's
outcome is - `writing`, `confirmed`, `differs`, `unconfirmed`, `refused` - and
the panel shows a confirmed write quietly and the others in the primary text
colour. F2, or a double-click, on a value that can't be written says why: read
only, not connected, changes off (with Allow changes beside it), a write in
progress, or the provider's own reason.

## A Command's or Service's values in the Batch row (BA-2, November 2026)

The Batch's "+" row takes a Command's or Service's values after its path, named:
`control.Scale value=2 factor=3`. `request_arguments` (new,
`RequestArguments.hpp`) reads that text against the request type, checks each
value as Details would and, when every one is valid, encodes the request.
`EndpointPaths::Pick` gains `tail` and `hasTail`: a line whose first word names a
Command or a Service is split into the path and its values; a Field still takes
none, and input to an endpoint that takes none is refused in words.
`DynamicBatch::schema()` is new.

`checkBatchPath` has three new statuses: `needs` (values missing; `next` names
the one Enter writes as `name=`), `error` (a value that is not one, a misspelt
name, an argument given twice) and `unnamed` (values typed without names;
`named` is the line with them written in). `input` now means only a struct or
an array argument, which Details fills. `adds` carries `arguments`, and its
message lists the values as they will be sent. `addBatchPaths` adds the typed
request, and names the item with its values in the line's own form, so a copied
item pastes back. `batchPathCandidates` shows a Command's or Service's named
signature - `(reference: f32)` - and, after the path and a space, the arguments
not given yet (`kindCode` `argument`), then a bool's or an enum's values.

A name half typed (`control.Scale fa`) is taken as a name, and a bool's or an
enum's value half typed as that value, not as a wrong value; `name=` waits for
its value quietly. On `needs` the check carries `line`, the line Enter writes:
the next `name=`, or the half-typed name or value completed. The Batch's own
refusals (changes off, a full Batch, items of an earlier connection) now come
as soon as the line names one Command or Service, not once every value is
valid. A Command or a Service that takes input is suggested with `follow` " "
and `continues`: choosing it, or Tab on its whole path, writes a space and
offers its arguments. An argument is suggested as `name=` and a value by its
name, with `completion` the whole line.

`PathAddRow` gains `setText()`, and Ctrl+Enter calls the adapter's `select(text)`
when it has one; `BatchAddRow` uses it to select the endpoint for Details, and
`selectBatchPath` puts each valid value typed into the draft (with changes
allowed; otherwise it only selects), by the argument's place and as the editor
takes it (`Item::editorText`: an enum by its code). On `unnamed` Enter writes
the names in and adds nothing. `selectBatchPath` now refuses only when the
selection holds an edit to lose (BA-1 refused whenever a Command or a Service
was selected).

## The live Plot, first slice (LP-1, November 2026)

`DynamicConfiguratorProvider` gains `watchTraces`, a `WatchTraces`: every
Watchlist value's readings kept in memory by its path - the last ten minutes,
at most 65,536 readings a value - whether it is plotted or not, filled from the
same completed reads `watchCompleted` announces, before the signal. A value
removed from the Watchlist keeps its readings and its line breaks there; a read
that brought no number (a failure, a drained request, a value no double holds
exactly) keeps its place with none. `WatchTraces` also holds which values the
Plot shows (`plotted`, `plot(path)`, `unplot(path)`, at most 16) and their
colours (`colorIndex`), so the Watchlist's menu and the Plot agree.
`plotValue(WatchValueBits)` is the one rule for a reading as a number.

`TracePlot` (QML) shows them: Follow, a chip per value with its newest reading
and ×, and `TraceView`, a C++ `QQuickPaintedItem` that draws the grid, the time
of day under it, one value axis and a line per value - raw while two readings
or fewer fall on a device pixel, else each pixel's first, lowest, highest and
last. It paints with QPainter, so it draws on every backend, the software one
included; the library takes no QtGraphs dependency. A host that links the
module statically calls `registerQmlTypes()` so `TraceView` is a QML type.

Following, the Plot's right edge is the newest reading; new readings only
mark the picture, drawn again at most every 50 ms. All rings together keep at
most 4,194,304 readings (64 MB): past it the oldest go, of values no longer
watched, then not plotted, the plotted last. `stopWatch()` and a disconnect
break every line (`WatchTraces::breakAll`). A text value is refused in words.

The Watchlist row's menu gains a checkable **Plot**. `TrendPanel` and
`TrendHistory` stay for now; the plan retires them when Trend draws with the
same component.

## Moving through the live Plot (LP-1b, November 2026)

`TracePlot` gains the presets `10 s | 1 min | 10 min | All` (All spans every
reading kept and grows while following), Zoom out and Zoom in, and a chip over
the plot's corner while it is held: "17 s behind · Follow (End)". `TraceView`
takes a drag (pan), the wheel (zoom about the pointer), Left/Right (pan a
tenth), +/- (zoom), Home (the oldest reading kept), End (follow), Space/H (hold
or follow) and 1-4 (the presets); panning, zooming and Home stop following,
and the view stays between the oldest and the newest reading kept. New on
`TraceView`: `showAll`, `preset` (10, 60, 600, 0 for All, -1 after a zoom),
`behindSeconds`, `choosePreset()`, `zoom(factor, at)`, `pan(part)`,
`toOldest()`, `follow()`.

## The live Plot's cursor and reference (LP-1c, November 2026)

`TraceView` draws a cursor under the pointer, snapped to the nearest reading
within 8 px, with a dot on each value's reading at or before it; Shift+Left and
Shift+Right step it reading by reading (from the newest in view when there is
none). A click, or Enter, pins a reference whose readings are copied then; a
click on it, or Esc, takes it away. `TracePlot` shows the cursor's time under
the axis ("12:04:31.250", "· 12.4 s ago" while following, "Δ 1.250 s · …"
with a reference) in a row of its own (`TraceView.bottomInset`), and each chip
shows its value at the cursor and its difference from the reference. New on
`TraceView`: `cursorShown`, `cursorUtcMs`, `cursorAgoSeconds`, `cursorX`,
`referenceShown`, `referenceUtcMs`, `referenceX`, `cursorColor`,
`referenceColor`, `dotRingColor`, `bottomInset`, `setCursorAt()`,
`hideCursor()`, `stepCursor()`, `pinReference()`, `clearReference()`,
`valueAt(path)`, `referenceValue(path)`.

## Lanes for booleans and enums on the live Plot (LP-1d, November 2026)

A plotted bool or enum is no longer drawn on the numbers' axis: `TraceView`
gives each a lane of its own under the numbers, a row high (`laneHeight`, at
most 40 % of the graph together): a bool a band while true and a line while
false, an enum a band per state (`laneFillColor`) with its name where it fits
(`laneTextColor`) and a mark where it changes. The value axis spans the numbers
only. `WatchTraces` gains `stateText(path, value)` ("true", "Idle", "Code 7")
and `setStates(path, names)`; the provider fills the names from each enum row's
editor choices. The chips say a state in words, with no difference.

## Zooming the values on the live Plot (LP-1e, November 2026)

The values axis is no longer fixed to the curves in view. `TraceView` has two
modes for it, reported by `valueAuto`: Auto fits every number in view (only the
focused curve while one is focused), and Manual starts as soon as the values are
zoomed or panned by hand - Ctrl and the wheel, or the wheel over the value
labels (`valuesArea`), a drag over the labels, Up/Down and Ctrl+Up/Down - and
keeps its range through Follow, the presets and time zoom. A, a double-click on
the labels or `autoValues()` returns to Auto. `focusedPath` (read-write) fits
the values to one curve and draws it heavier; setting it returns to Auto. New
invokables: `zoomValues(factor, at)` and `panValues(part)`. `TracePlot` shows
an "Auto (A)" chip in Manual, a "Fitted to ..." chip while focused, and focuses
a curve on a click on its chip's name.

## Curve settings and measurement points on the live Plot (LP-1f, November 2026)

Each curve has a look of its own again, kept for its path whether plotted or
not: `WatchTraces.setAppearance(path, color, k, b)` sets its colour (`""` for
its palette place, else `#rrggbb`) and the multiplier and offset it is drawn
with, y = k x reading + b, for display only - the rings, the chips and the
cursor keep the readings. `setPoints(path, mode)` (0 as the Plot, 1 show, 2
hide) and the Plot-wide `showPoints` draw a dot at each reading of a raw curve.
`appearanceChanged` and `appearanceRevision` report a change. `capture()` and
`restore(map)` carry the plotted curves in order, every look and `showPoints`,
for a project to keep. `TraceView` gains `curveColor(path)` and `drawnDots`.
`TracePlot` opens a curve's settings from its chip's colour mark, tags a scaled
chip ("×100 +0.5"), and has a chip menu and a graph menu (right-click, Menu,
Shift+F10).

## Batch polish (BA-3, November 2026)

`BatchPanel` makes the item just added the current one, highlighted and in
view, while the keys stay in the "+" row; a click makes an item current. An
item's name cut short shows whole on hover, and each item row has the
accessible name "Item 4, service control.Scale value=2 factor=3, Ready".
Beside the add row's notice, "Fill in Details" (tooltip "Fill in Details
(Ctrl+Enter)") does by pointer what Ctrl+Enter does: it selects the Command or
Service the line names in the Device tree with the values typed there; it
takes no focus and shows only while the line names one.

## The Watchlist holds 8192 values, the Plot's rings 256 MB (WL-7, November 2026)

`watchlistRowLimit` is 8192 (it was 1024) in both providers, for whole Fields
and values inside struct and array Fields; `watchLimit` reports it, and
adding past it still counts the rest as `capacity`. A cycle then needs at
most 256 ReadMany portions of 32. `WatchTraces::keptTotal` is 16,777,216
readings, 256 MB (it was 64 MB); the drop order and the ten minutes and
65,536 readings a value are unchanged. Code that assumed 1024 should read
the constant.

## A pictogram says why it cannot act (FL-1a, November 2026)

`IconToolButton` gains `disabledReason`, a few words on why the action cannot
run now ("not connected", "select a file first"). While the button is disabled
the reason follows its name in brackets in the tooltip, in place of the
shortcut ("Show the project folder (no project open)"), and is its
`Accessible.description`; enabled, nothing changes. A disabled control still
gets hover in Qt 6, so the tooltip shows on a disabled button; it is no longer
drawn with the hover fill, which looked as if it could be pressed. Callers that
set no reason see no difference.

## A descriptor's problem in words; values.bin not blocked by it (FL-1b, November 2026)

`DescriptorContent::check(bytes)` returns why bytes are not a descriptor this
program reads, and `DescriptorContent::phrase()` says it in the files-only
card's words: "it is empty", "it is N bytes, more than the 4194304 bytes this
program accepts", "it is version N; this program reads version 3", "it ends
early, at byte N", "its fingerprint does not match its content", or "its bytes
are not laid out as a descriptor (at byte N)" - the byte only where the header
shows it. `DescriptorContent::error()` is that phrase; "not a descriptor this
program reads (status 1, error 3)" is gone.

`OpenFiles::setCodecProblem(codec, sentence)` lets a codec say its failure in a
sentence of its own, `%1` the reason and `%2` the view shown instead (Table,
Text, Hex); `installTelemetryCodecs` gives the Descriptor codec "This descriptor
cannot be read: %1. It is shown as %2.", and a fingerprint that does not match
reads "…, so it was changed after it was built". Other codecs keep "Not a valid
<name> file: <reason>". `FileContent::setCodecs` takes the sentences as an
optional third argument.

The Values codec, and the context's search of the devices' folders, no longer
take a descriptor whose header names the right fingerprint but whose bytes do
not read. values.bin beside such a copy is read with the context's descriptor
of its fingerprint (the connected device's first); with none it waits as before
and `ValuesContent::besideProblem` says "values.bin cannot be decoded:
telemetry/descriptor.bin beside it cannot be read.", which `ValuesView` shows
in place of "No descriptor with this fingerprint was found".

## Files a host keeps read-only; a broken copy's way back (FL-1c, November 2026)

`OpenFiles::setReadOnlyLookup(lookup)` takes, for a device's path, why its copy
is not edited in the Viewer (a sentence), or empty. `FileContent` gains
`readOnlyReason` from it - never for a file opened from disk - and
`setEditing(true)` does nothing while it is set; a path that becomes read-only
ends editing, keeping any edits. Restore the device's version, Save, Undo and
a saved copy elsewhere still work: they are how a broken copy is mended. The
library sets no lookup itself: the host says which files and in which words.

`FileEditTools`' Edit is off with the reason as its `disabledReason`;
`HexPane`'s Edit bytes, Paste over the bytes and Replace… say "(read-only)",
Ctrl+H opens Find with the reason, and the state line says "Read-only" with the
reason on hover. When a codec cannot read the file, `FileViewer` follows the
reason with two links - Restore the device's version (when the device's bytes
are known and differ) and Read again from the device (when `reloadable`) -
in `fileViewerCodecProblemBar`; the reason keeps its `fileViewerCodecProblem`
label. New on `FileViewer`: `codecFailed`.

## What a project's copy is before a read replaces it (FL-1d, November 2026)

`DeviceFileTransfers::copyState(localFile, devicePath)` (static, invokable)
returns `exists`, `known` (the device's bytes as read are kept and check),
`differs` (bytes of the copy that are not those, a difference in length
included), `savedAt`, `readAt` and `written`. A host asks before reading the
device's file over a copy that exists and differs, or whose device's bytes are
not known; opening reads over a copy the same as the device's bytes as
before. Nothing else changes: `openIn` still replaces the copy it is given.

## Plotting from the Watchlist, and the graph's menu (LP-1g, November 2026)

`WatchRows.plotValues(row)` gives the values the Plot takes for a row - every
value under a node, or the selection's when the row is in it - as
`{path, number}`, `number` false for a value of no number type read as text.
`WatchlistPanel` uses it for Ctrl+P and its row menu ("Plot 3 values" on a
selection or a node; every value on the Plot already takes them all off) and
refuses text in words. `TracePlot`'s graph menu gains Follow, Pin reference
here, Remove reference and Remove all curves; Delete on a chip's settings
button takes that curve off.

## Gaps and values no longer watched on the live Plot (LP-1g, November 2026)

`WatchTraces.breakAll(reason)` now records why nothing was read
(`PauseReason::Stopped` from stopWatch, `Disconnected` when the provider
retires) as a `Pause` from the break to the next reading; `pauses()` keeps
the last 1,024. `TraceView` fills each with `gapColor` (TracePlot passes
`Theme.surfaceAlternate`) and captions it "Watchlist stopped 12:05:10" or
"Disconnected 12:05:10" where the words fit; `drawnGaps` counts them.
`WatchTraces.watched(path)` and `lastReadUtcMs(path)` tell a value taken out
of the Watchlist: its chip says "not read since 12:05:10" in the muted colour,
and its line ends in an open circle (`drawnEnds`).

## The session runs only when it has work (SDK-2b, November 2026)

The SDK's Qt `ConnectionSession` no longer runs a pass every 5 ms
(telemetry-sdk #63). It runs one when it has work, publishes `progressed()`
only after a pass that did something, and keeps a 1 s heartbeat while idle.
UX is pinned to that SDK and follows it:

- **Requests put straight into the session's Workbench wake it.**
  `DynamicConfiguratorBinding` has a new signal, `submitted()`: once for every
  request a provider puts in the owner's queue - Refresh, Apply, Command,
  Service and both steps of a Watchlist row write - synchronously, once the
  queue has accepted it, never for a refusal. `QtConnectionBinding` connects it
  to `ConnectionSession::wake()`. A host with a binding of its own over a
  session's `workbench()` or `storage()` must connect it too
  ([DynamicConfigurator.md](doc/DynamicConfigurator.md#ownership-and-progress));
  otherwise each such request waits for the heartbeat, up to a second. A host
  that progresses its owner on its own clock may ignore the signal.
- **Previews keep a timer of their own.** `EndpointPreviews` started its next
  cycle, and moved the ages shown on, only when the session's progress polled
  it; with an idle session they stopped. A single-shot timer now wakes
  `poll()` for the next cycle and for the next whole second, only while Fields
  are in view and the source is current. Replies are still taken in on
  `progressed()`. New: `nextPollInMs()`, -1 while the timer is off.
- **Transfers stay live.** `DeviceFileTransfers` republishes the running
  transfer's row on a 250 ms timer, which stops once nothing runs, so the rate
  and "waiting for the device…" stay current while the session waits on the
  device and publishes nothing.
- **The Inspector example's TCP mode** wakes its session after each accepted
  Refresh, Apply, Command, Service and Watchlist read, and on its Configurator
  panels' `submitted()`.
- The Watchlist has its own timer and is unchanged. Code of your own that
  refreshes on `progressed()` as if it were a clock needs a timer of its own.

Measured over localhost TCP, Windows 11, MinGW 15.1, Qt 6.12.0, each request
sent with the session at rest (`tests/qt_connection`): with the new SDK and the
UX before this change, Refresh, Apply, Command, Service and a row write took
930-950 ms each (the first Refresh 350-370 ms, by the heartbeat's phase); with
the wake, 0-1 ms each, in three runs of each. The Inspector's TCP Refresh,
Apply and Configurator panel Refresh went from 930-950 ms to 0 ms
(`tests/inspector_tcp`). The `tests/qt_connection` native check, whose waits
had gone to the heartbeat, ran in 75 s before and runs in 8 s now. Before,
previews over TCP were never read at all; now a preview at a 1 s interval is
read again 1000-1047 ms after it landed, the session publishing nothing in
between. A download the device holds back was published 0 times in 6 s before;
now it is published 5-6 times in about 3 s, the rate and then "waiting for the
device…" shown on time, while the session publishes nothing.



## Details: the cell is the editor (BA-4·0a, November 2026)

- **No Edit button.** `EndpointPanel` no longer shows Edit. A Field's values are
  editable in place while it has been read, is writable and changes are
  allowed; the first valid change opens the draft and a draft that is equal to
  the value read again, with no invalid text left, closes itself. Cancel and
  the accent Apply show only while a draft exists, and Read hides meanwhile.
  Execute and Call are the accent action of a Command and a Service. A check
  that clicked `editButton` opens a cell instead: click its `valueText` (it
  carries `scalarName`), or call the cell's `begin()`.
- **`setScalarText` opens and closes the draft.** The Dynamic and Static
  providers and the Inspector example accept text for a Field that has no
  draft yet when it may be edited (`canEdit`), and open the draft then.
  `beginEdit()` is unchanged for hosts that open a draft themselves. A host's
  own provider for `EndpointPanel` either does the same or opens a draft in
  `beginEdit()` before the panel's first `setScalarText`; the panel calls only
  `setScalarText`.
- **`ValueModel::setEditOffer(bool)`** makes a Field's scalar rows `editable`
  before a draft exists. The Dynamic provider and the Inspector example keep it
  up to date; a host with its own `ValueModel` owner calls it when its Field may
  be edited. New role `takes` (Dynamic and Static): what a cell says while its
  text is no value, "Enter a number from 0 to 255.". The Static `ValueTree`'s
  `editable` role is true for a read, writable Field while changes are allowed.
- **`ValueCell.qml`**, new in the module: the value cell Details uses for its
  values and its response, and the Batch will use. It is a value until opened
  (a click, or F2 or Enter on its row), then a text field or a choice one row
  tall; edits are live; Enter keeps, Tab and Shift+Tab keep and move on, Escape
  puts back the value it had when opened, and leaving with text that is no
  value puts back the last value. Ctrl+Enter applies, executes or calls. The
  editor is a `QtQuick.Controls.Basic` TextField in every host style.
- **Changed behaviour for checks:** blurring a cell with invalid text no longer
  keeps the raw text; the last value comes back. "Enter a valid value." is gone:
  the words name the type's range. Bool choices read "false" and "true" (their
  codes stay in `editorChoices`). Integers take hex as the value's bits at its
  width (`detail::parseScalar`), as the Watchlist does.
- **Details reads a picked Field once while changes are allowed**, so its
  cells can be edited at once: one FieldRead per selection that has no value
  yet, none while another request is pending, none with changes off. A check
  that counts reads after selecting a Field with changes allowed counts one
  more; one that wants the unread definition turns changes off first.

## Details looks like the family (BA-4·0b, November 2026)

- **Header, line 2, status line.** The header holds the path (elided in the
  middle) and the panel's actions in a row at the right, which take their own
  row below 360 px. Under it a `ProgressLine` (`endpointProgress`) runs while
  the provider is busy; the BusyIndicator is gone. Line 2
  (`endpointSelectionInfo`, a caption) says the selection in words, from the
  provider's `selectionInfo.detail` ("Field · f32 · 4 bytes · read only"),
  which the Dynamic provider now supplies; other providers get it composed.
  The status line (`endpointStatusLine`) replaces "Local draft",
  `definitionUnreadNote`, "Previous connection" and the bottom
  `writeOutcomeLabel`, `commandOutcomeLabel` and `serviceOutcomeLabel`, which
  are removed. After a disconnect a category panel's status line keeps its
  outcomes as "Before the connection dropped: …". A check that read those
  labels reads the status line.
- **`DynamicConfiguratorProvider::detailsStatus`** (new, `{text, failed,
  tip}`): "Read 12:04:31", "Edited, not applied · 2 changes", "Applied
  12:05:02 · read back", "Executed 12:05:10 · accepted", "Called 12:05:21 ·
  took 3 ms", "Reading…", "Not read yet", "Not executed yet", "Not called
  yet", and on a failure "Couldn't write: the device does not take this
  value." with `failed` true (an error glyph, the text in the primary colour).
  A provider without it gets a status line made from its outcomes.
- **Tables.** No root rows: a struct's or a request's members are the top rows
  (`ValueModel::contentRoot()`, used as the TreeView's `rootIndex`; the model
  keeps its root, so C++ code that walks `index(0, 0)` is unchanged). Rows are
  striped with `surfaceAlternate`, hovered with `stateHover`, selected with
  `stateSelected` (`stateSelectedInactive` without focus). Columns follow
  family spec A3: Name fills, Value grows to the widest value shown, Type to
  the widest type (40 to 128 px) and hides before Name is narrower than 96 px;
  nothing scrolls sideways any more (the horizontal scroll bars are gone).
  New token `Type.columnGap` (12 px at the default body).
- **Section headings and captions.** A Command's values are headed
  "Arguments", a Service's "Request" and "Response", each once, under the
  caption "Start at zero, not at the device's defaults."; a Service that takes
  nothing says "Takes no request values.". The panel has no card and no radius
  any more (`framed` keeps only its padding).
- **Unsent and stale.** New `ValueModel` roles `unsent`, `stale` and
  `staleNote`, properties `stale` and `staleNote`, and `texts()`,
  `setBaseline()`, `clearBaseline()`, `unsentCount()`, `baselineLine()` and
  `setStale()`. A draft's value that differs from the value read, and a
  request's value that differs from the one last sent, have a 2 px accent line
  at the row's left. A Service's response whose request changed since the call
  is italic and muted under "From the call at 14:02:11, with value=2 factor=3;
  the values changed since." (`responseStaleNote`).
- **For the Batch's pane (BA-4a)** the panel takes `title`, `infoPrefix`,
  `actionsComponent` (replaces Read, Cancel, Apply, Execute and Call) and
  `emptyResponseText`; `refusalText` and `contextHelp` may be set.
## One history for Undo and Redo: the core, the Watchlist and files (UR-1, UX-A, November 2026)

The Watchlist's single Undo slot and the hex editor's own undo stack give way
to one kind of history, `UndoHistory` (README, "Undo and Redo"). A host makes
one for its workspace and gives it to its providers; a file keeps its own.

- **`undoWatch()` and `canUndoWatch` are removed: use `provider.history`.**
  Both providers have `history` (an `UndoHistory*`, read and write, null by
  default, `historyChanged`). A host that wants Undo makes `UndoHistory {}`
  (call `registerQmlTypes()` first, as for `HexView`) and assigns it; its
  `undo()`, `redo()`, `canUndo`, `undoText` and `undoSerial` replace the old
  pair. Without a history nothing is recorded. Steps stack: another change no
  longer takes the last one's Undo away, it goes on top of it.
- **`FileContent.canUndo`, `canRedo`, `undo()` and `redo()` are removed: use
  `content.history`.** Its steps are named with the file ("Overwrite 4 bytes in
  values.bin"); it keeps 1000. Typing merges into the step before only within
  two seconds now, as well as where it stopped and not across a save.
- **More is a step, and by path.** `addWatch`, `addWatchMany`, `removeWatch`,
  `removeWatchRows` and `clearWatch` record a step as the boxes and
  `addWatchPaths` did; so do `chooseWatchFormat`, `setWatchRowFormat` and
  `resetWatchFormats`. A step holds rows by path, not by key, so it can be
  undone with no device - the rows come back kept by their paths and are found
  again on the next device that has them - and on a device with another
  descriptor, where what it lacks comes back as rows that say so. Format
  choices within two seconds merge into one step. Restores stay out of the
  history: `restoreWatchBindings` no longer drops anything, it adds nothing.
- **Merging by key.** `UndoHistory::record(text, parts, mergeKey,
  mergeWindowMs)`: steps of one key merge within two seconds unless the caller
  says otherwise; `0` merges for as long as the key stays the same, and the
  caller ends it by changing the key (an editor, when its cell is left).
- **Results carry the step.** `setWatchMany`, `addWatchMany`, `removeWatchRows`,
  `addWatchPaths` and `resetWatchFormats` add `serial` to their map: the step's,
  0 when none was recorded. A notice that offers Undo shows it while
  `history.undoSerial` is that serial.
- **`StaticConfiguratorProvider.removeWatchRows(rows)`** is new, as
  Dynamic's, so the Watchlist removes several rows as one step there too.
  Static's steps wait while it polls; its `blockedReason` says so.
- **`DynamicWatchlist.restore(removed)` is replaced by `putBack(rows)`**, rows
  by place and path, which needs no device.
- The panels' own Ctrl+Z, notices and the two questions are UX-B's (below).

## The live Plot's changes as steps (UR-1, UX-D, November 2026)

The live Plot records into the same history as the Watchlist (README, "Undo
and Redo").

- **`WatchTraces.history`** (read and write, `historyChanged`) is new. A
  Dynamic provider gives its traces its own history when it is given one; a
  host with traces of its own sets it there. Null records nothing.
- **Steps.** `plot(path)` ("Plot device.Voltage"), `unplot(path)` ("Remove
  device.Voltage from the Plot"), `setAppearance` ("Change the curve of ..."),
  `setPoints` ("Change the points of ...", one curve's changes within two
  seconds merging) and `showPoints` ("Show measurement points", "Hide
  measurement points") are each a step. Kinds: `plot.curves` (by path, with
  the curve's place and colour), `plot.look` (by path: colour, k, b, points)
  and `plot.points`. Undo puts a curve back in its place with its colour; a
  colour another curve took meanwhile gives way to the first free one.
- **New: `plotMany(paths)` and `unplotMany(paths)`**, several curves as one
  step: the Watchlist's Plot (Ctrl+P on a selection or a node) and the Plot's
  "Remove all curves" ("Remove all curves from the Plot") use them, so one
  press is one step. `plotMany` answers `{added, refusal, last}`.
- **`restore(state)` records nothing**: a project's Plot put back is no step.

## The Batch's changes as steps (UR-1, UX-C, November 2026)

The Batch records into the same history as the Watchlist and the Plot (README,
"Undo and Redo").

- **`DynamicBatch::setHistory(history)`**; a Dynamic provider gives its Batch
  its own history when it is given one. Null records nothing.
- **Steps, kind `batch.items`.** Add ("Add device.Voltage to the Batch", "Add 3
  items to the Batch"), remove ("Remove device.Voltage from the Batch"), move
  ("Move device.Voltage to item 2 in the Batch"; moves of one item within two
  seconds merge, and one back where it started leaves none) and Clear ("Clear
  the Batch"). Execute Batch is never a step; a step waits while a Batch is in
  flight: "Wait for the Batch to finish."
- **`BatchRow.uid`** is new: a row's identity to the history, given when the
  Batch takes the row and kept through Execute. `BatchRow` gains `operator==`
  and is a Qt metatype.
- **Rows go back whatever the connection.** Undo puts rows back by uid in
  their places, skipping the session refusal: a row of an earlier connection,
  or put back with none, comes back historical, as a reconnect leaves rows -
  shown, never sent again until cleared.
- **The serial reaches the panels.** `addBatchPaths` answers `serial`, and
  `DynamicBatch::lastSerial()` gives the last change's. `PathAddRow`'s adapter
  answers `add(lines) -> {notice, undoable, serial, clear}` and the row emits
  `added(notice, undoable, serial)`; `BatchAddRow` and `WatchAddRow` give the
  step's serial, and the Batch's additions are undoable.

## Ctrl+Z in a window: the router, scopes, notices and buttons (UR-1, UX-B, November 2026)

The panels stop answering Ctrl+Z themselves; a window has one router (README,
"Ctrl+Z in a window").

1. **Panels no longer take Ctrl+Z: one `UndoRouter` per window**, its
   `workspace` the host's `UndoHistory`, and `UndoScope.refusal` on areas that
   act on the device - Details: `UndoScope.refusal: details.undoRefusal`, the
   words `EndpointPanel.undoRefusal` holds. The Watchlist's
   `Keys.onShortcutOverride`/`onPressed` for Ctrl+Z, its `undo()` and its
   `recorded` property, and `HexView`'s Ctrl+Z and Ctrl+Y are gone. A
   `FileViewer` is an `UndoScope` for its file's history, so Ctrl+Z in it takes
   the file's step. `registerQmlTypes()` is needed for the router, as for
   `HexView`.
2. **`FileEditTools` has no Undo and Redo buttons: use `UndoButtons {
   router }`.** Its Write to the device says "Undo changes only the copy on
   this computer." in its tooltip; `IconToolButton.note` is new for such a
   second clause.
3. **The questions are gone**: `clearWatchDialog` and `removeWatchDialog`, with
   `clearWatchConfirm`, `clearWatchCancel`, `removeWatchConfirm` and
   `removeWatchCancel`. Clear the Watchlist (no ellipsis) and removing several
   values act at once and say so with Undo ("Cleared 66 values · Undo");
   `WatchlistPanel.removeAt(row, own)` loses its `confirmed` argument;
   `clearAll()` is new.
4. **One notice component, `UndoNotice`.** The Watchlist's notice line is one
   (`watchNotice`, its link `undoNoticeLink`, the old `watchNoticeLine` and
   `watchUndo` gone); so is the Device tree's status line
   (`endpointWatchSelectionStatus`, its link `undoNoticeLink`;
   `endpointWatchUndo`, `undoStatusStep()`, `canUndoStatus`, `statusSerial`,
   `statusRevision` and the writable `watchStatusFull` gone; `watchMarkStatus`
   is read-only). After an undo a notice says "Undone: ... · Redo".
5. **`EndpointTreePanel.watchBoxes`** is new (default true): false offers no
   watching at all, for a second device's tree.
6. **`UndoHistory`**: `done` gains `kinds`; `redoBlockedReason`,
   `markNoticed()` and `noticed()` are new; a step taken ends the irreversible
   note. Both providers call `noteIrreversible` as Apply, Execute, Call and a
   Watchlist row write are sent, and Dynamic's Execute Batch; Static's
   `apply()`, `executeCommand()` and `callService()` too. `FileContent.writing`
   is new: while the host writes the copy to the device, the file's steps wait.

## The live Plot's time axis from the start of reading (LP-1h, November 2026)

`TraceView.fromStart` switches the time axis between the time of day (the
default) and the time since reading last started: the end of the last stop
or disconnect up to the right edge, else the first reading, whose time of
day is `originUtcMs`. Labels read "12 s", "1:30", "1:02:00" or "−0:12".
`TracePlot`'s axis caption is now a flat button, "Time of day ▾" or "From
start ▾", with a two-item menu; with the axis from the start, the cursor chip
reads "17.911 s · 22:27:02.379".

## A recorded run on the Plot's view (TR-2, November 2026)

`WatchTraces::setRecorded(path, readings, states)` and `setAnchor(anchor)`
let a host show a recording with the same TracePlot: a path's readings, one
run's, in time order and NaN for a gap, with the anchor that gives them a
time of day. The live rules do not apply to them (no ten minutes, no cap per
path) and the path counts as watched. `TraceView` fits its values afresh when
its `traces` change or a curve is plotted or removed.

## Dragging rows onto the Plot and the Watchlist (LP-1g3, November 2026)

The Watchlist's list and the Device tree no longer scroll by a mouse drag
(`acceptedButtons: Qt.NoButton`; the wheel, a touchpad, the scroll bar and a
touch screen still scroll): a mouse drag takes rows instead, as an automatic
drag with the type `application/x-telemetry-paths`, JSON
`{"from": "watchlist" | "device", "paths": [...]}`, and the paths as plain
text. A Watchlist row carries its values (`WatchlistPanel.dragPaths(row)`, the
selection's when the row is in it); a Device tree row its endpoint's path, a
group or a category every endpoint under it
(`EndpointTreePanel.dragPaths(index)`). `TracePlot` gains an optional
`provider`, `dropPaths(payload)` and a `notice` line: a Watchlist drag plots
its values; a Device tree drag joins the Watchlist first and plots the values
under what was dropped. `WatchlistPanel.dropPaths(payload)` adds a Device tree
drag. Both show a frame and what a drop will do while a drag is over them.

## A recorded run on the Plot's view (TR-2, November 2026)

`WatchTraces::setRecorded(path, readings, states)` and `setAnchor(anchor)`
let a host show a recording with the same TracePlot: a path's readings, one
run's, in time order and NaN for a gap, with the anchor that gives them a
time of day. The live rules do not apply to them (no ten minutes, no cap per
path) and the path counts as watched. `TraceView` fits its values afresh when
its `traces` change or a curve is plotted or removed.

## Analysis on the Plot: box zoom, Back, copy and save, Measure, find (November 2026)

`TraceView` gains, from the designer's analysis audit: a box drawn with Ctrl
and a drag (`zoomToBox`, `boxShown`) and a way back through every view moved
by hand (`goBack`, `canGoBack`; Backspace, Alt+Left); the readings of the
range as text and CSV (`valuesText`, `readingsInRange`, `saveValues`); an end
pin beside the reference (`endShown`, `endUtcMs`, `endX`, `pinEnd`,
`clearEnd`; Shift and a click, Shift+Enter) making the range measured,
copied and saved (`measureRange`); per-curve statistics over it
(`statistics(path)`); `putCursorAt(utcMs)`; and `stepChange(direction)` with
`findFailed(words)` (Ctrl+Right, Ctrl+Left). `TracePlot` adds the Back
button, the Measure table (M), copy picture (Ctrl+C), copy values
(Ctrl+Shift+C), save as CSV, the graph and chip menu entries, and says each
result in its notice line. `Clipboard.setImage` and `hasImage` are new;
`WatchTraces.categorical` is invokable from QML.

## The Batch's items carry their values (BA-4a, November 2026)

- **The right pane is Details.** `BatchPanel` shows the selected item in an
  `EndpointPanel` over the new `provider.batchItem` (a `BatchItemDetails`):
  a Command's arguments, a Service's request and response, a write's value, a
  read's value read, under the item's path and "Item 3 · Service · …". Choosing
  an item shows it at once: the Select button is gone, and the keys move the
  selection too.
- **Values are set on the item, live.** A cell's text goes into the item's
  request as it is typed (`BatchItemDetails::setScalarText`), the row's line
  follows ("value=2 factor=0.1"), and each value is one step of the central
  Undo ("Set factor of item 3", kind `batch.request`, merged until the cell is
  left: `closeValue()`). Items of an earlier connection keep their values and
  are not edited; their steps are skipped.
- **Read | Write.** A Field that can be read and written has a Read | Write
  switch in the pane's header; a write starts from the value last read, else
  from the type's initial value; the change is one `batch.items` step that
  keeps the item's uid ("Make item 2 a write").
- **`BatchRow`** gains `sent` (the request as Execute last sent it), `line` and
  `at`; `BatchListModel` the roles `line`, `changed` (the request differs from
  what was sent), `at` and `uid`, and `update(row, value)`.
- **`DynamicBatch`** gains `values()`, `selectedRow()`, `canEdit()`,
  `setScalarText()`, `closeValue()`, `setRequest()`, `replace()` and
  `lineOf()`. A read's value is now in `values()`, not `responses()`, which
  holds a Service's response only.
- **`ValueModel::resetDraft(RequestEditor)`**: an editable projection of a
  request editor's draft.
- **Removed:** `DynamicConfiguratorProvider::batchResponses` and
  `batchResponseEndpoint`, and the Batch panel's response tree
  (`batchResponseTree`, `batchResponseHeading`, `batchResponseEmpty`). Read
  the selected item's values and response from `batchItem`.
- `EndpointPanel` takes `emptyText`, what it says with nothing selected, and
  asks a provider with `closeValue()` to close a value when its cell closes.

## The Batch's "+" is a finder (BA-4b, November 2026)

- **Commands and Services are added at their initial values.** A Command or a
  Service that takes input is added like one that takes none, its request at
  the SDK's initial values (zero, false, an enum's first named enumerator:
  `RequestEditor::initialize`, from telemetry-sdk #64), and its values are set
  on the item. The line under the row says what it starts at: "Adds a call of
  Service control.Scale as item 3, with value 0 and factor 0; …". A write-only
  Field is added as a write.
- **Values typed after a path are refused:** `Set values on the item, not here:
  remove "value=2".` The `needs`, `unnamed` and `input` statuses of
  `checkBatchPath`, its `arguments`, `next`, `line` and `named` keys, and the
  argument and value candidates are gone.
- **Headings.** `batchPathCandidates` lists its candidates under headings,
  Fields, Commands and Services in that order: a heading is `{heading: true,
  path, completion, word, category, count, shown}`, a candidate carries
  `section`. Empty text lists up to eight of each kind. No group rows. A kind
  word first may be `field`, `command` or `service`, singular or plural, or
  `read` (`endpoint_paths::kindCategory`). `PathAddRow` skips headings with the
  keys, and a heading's click writes its kind word before the text.
- **Removed:** `DynamicConfiguratorProvider::canAddBatch(operation)`,
  `addBatch(operation)` and `selectBatchPath(text)`; the Batch panel's
  operation box, **Add selected draft** and **Fill in Details**;
  `BatchAddRow`'s `selected` signal and its Ctrl+Enter; `PathAddRow`'s
  `follow` and `continues`; and from the installed `RequestArguments.hpp`,
  `parse`, `check`, `Given`, `Item` and `Result` (`arguments`,
  `signatureText` and `valueType` stay). A host that added a prepared draft
  with `addBatch` adds the path with `addBatchPaths` and sets the values on
  the item (`batchItem.setScalarText`).

## The Batch's rows, drop and status line (BA-4c, November 2026)

- **Rows.** The Up, Down and Remove buttons are gone. The hovered or current
  row shows `...` (`batchRowMenuButton`, the row's menu) and × (`removeBatchButton`,
  "Remove item 3", Delete). A right click or Shift+F10 opens the menu (`batchRowMenu`):
  Move up (Alt+Up), Move down (Alt+Down), Make it a read, Make it a write (a
  Field that can be both, as the pane's Read | Write switch) and Remove (Delete).
- **Drop.** Paths dragged from the Device tree or the Watchlist
  (`application/x-telemetry-paths`, as the Watchlist and the Plot accept) can be
  dropped on the list (`batchDrop`): a focus-ring frame and "Drop to add 3 items
  to the Batch"; they are added as the "+" row adds them, at their initial
  values (`BatchPanel.dropPaths(paths)` over `addBatchPaths`).
- **The status line in words.** `DynamicBatch::status()` (`batchStatus`) says
  "Sending 3 items in one request…", "Executed at 14:02:11 - 3 of 3 done." (or
  "…; item 3: invalidargument." for the first item not done), and for a run that
  failed as a whole: "No reply in time. The items may have run; nothing is sent
  again by itself.", "The reply was lost: the items may have run. Check the
  device before executing again.", "The device was busy and ran nothing.
  Execute the Batch again in a moment." Items of an earlier connection: "These
  items are from an earlier connection and are never sent again. Clear them to
  start a new Batch." It is empty while there is nothing to say. The old words
  ("Pending - one ordered Batch request", "Batch reply received - inspect each
  item", "OutcomeUnknown - may have executed; no automatic retry", "QueueFull -
  …") are gone; a host that matched them matches the new ones, or the item
  facts in the `result` role. An item with no checked outcome reads "Outcome
  unknown", "No reply" or "Not sent".
- **`batchAttention`** (`DynamicBatch::attention()`): the status line asks for
  attention - a run that failed, or an item not done; the panel draws it in
  the warning colour, else muted.

## The Batch: one-line rows, drag to reorder, Execute as the accent (BA-4c, November 2026)

- **One line per item.** A Batch row (`batchRow`) is `Type.rowHeight` (22 px)
  tall and striped, as every table of the family: the number (`batchRowNumber`,
  caption monospace, muted, right-aligned), the kind in its own column
  (`batchRowKind`: "read", "write", "command" or "service", caption,
  secondary), the line in monospace (`batchRowName`, whose `text` is the whole
  line: the path bright and cut short in the middle, its values quieter, with
  the whole line in a tooltip when cut) and the outcome (`batchRowOutcome`,
  caption, right-aligned). The 64 px two-line rows and the per-row "Draft" are
  gone; an item being sent reads "Sending…", one of an earlier connection
  "earlier connection", muted. A failure carries the error glyph and the error
  colour; `...` and × keep their place on every row, shown on the hovered or
  current one, so nothing moves on hover. Selection, hover and the focus frame
  are Details'.
- **`failed`**, a new role of the Batch's list (`BatchListModel::FailedRole`):
  the item's outcome is a refusal, an unreadable value, or no checked outcome
  after a run. A host's own list without it shows no failures.
- **Drag to reorder.** A mouse drag on a row moves the item (`batchRowDrag`, a
  `DragHandler`); a 2 px accent line (`batchMoveLine`) shows where it would
  land, and the release makes one move. Touch, the wheel and the scroll bar
  still scroll: the list takes no mouse buttons for flicking
  (`acceptedButtons: Qt.NoButton`, as the Device tree). Paths dropped from
  other panels (`batchDrop`) still join the Batch as before; the reorder drag
  carries no mime data and never reaches that drop.
- **`moveBatchTo(row, to)`** on the Dynamic provider, over the new
  `DynamicBatch::moveTo(row, to)`: the item at `row` to place `to`, the others
  closing up, the selection following its item. It is one UR-1 step of the
  existing `batch.items` kind ("Move device.B to item 3 in the Batch"), merged
  with that item's other moves within two seconds as `move()` is; only the
  moved item's place is stored, and Undo puts every item back. `move(row,
  delta)` is now `moveTo(row, row + delta)`. A host provider without
  `moveBatchTo` is moved one place at a time through `moveBatch`.
  `BatchPanel.moveItem(from, to)` is the panel's entry for both.
- **The header.** The fold (`batchToggle`) keeps the panel's title and counts
  "3 of 32 items"; Clear (`clearBatchButton`) is flat, beside it at the left,
  with the tooltip "Remove every item. Ctrl+Z puts them back."; Execute Batch
  (`executeBatchButton`) is the panel's one accent button at the right, as
  Details' Apply, Execute and Call, with the tooltip "Sends every item in one
  request, in order. This cannot be undone." A `ProgressLine`
  (`batchProgress`) under the header shows a run. The panel's background is
  `Theme.surfaceWindow`, with no card or radius.

## The Batch's "+": Enter adds at once (November 2026)

- **Enter adds.** A half-typed name ("Volt", "Enter takes measure.Voltage.")
  used to only write the first suggestion into the field, and so did Enter on
  a suggestion reached by the arrow keys or after a heading's click: Enter
  seemed to do nothing until it was pressed again. Now Enter, or the keypad's
  Enter, adds at once: the suggestion the keys moved to; else the endpoint the
  whole line names (a whole path is added as typed, even when longer paths are
  listed above it); else the highlighted or first suggestion. A name two
  endpoints share, with the list shut, opens the list first; a heading or a
  container is still narrowed to or stepped into. A line that names nothing
  adds nothing and says why, as before.
- **`PathAddRow.enterAdds`** (default false) turns this on, and
  **`PathAddRow.highlightBest`** (default false) highlights the best match as
  the suggestions come, so the row shows what Enter takes. `BatchAddRow` sets
  both; the Watchlist's row keeps its own behaviour. `PathAddRow.take(index)`
  is what Enter does with a suggestion, and `pickedByKeys` says whether the
  highlight was moved by the arrow keys.

## ValueCell: every choice with its code (November 2026)

- **Codes beside the names.** A bool's list and closed box read "false (0)"
  and "true (1)" (they had read false and true since BA-4); an enum's read
  "Idle (0)", and so does an enum's closed cell, which had shown the name
  alone. This holds wherever ValueCell is used: Details, the Batch's request
  and write cells and any host table.
- **`ValueCell.hexCodes`** (default false) writes the codes in hexadecimal,
  "Idle (0x00)", padded to the type's width, as the Watchlist's hex form
  shows them (WL-8).
- A host check that compared a bool choice's `currentText` with "false" or
  "true" compares it with "false (0)" or "true (1)"; the value written is
  still `false` or `true`.

## The designer's fixes to the Plot's analysis tools (November 2026)

From the design review of the analysis tools. **Behaviour changes:** "From
start" counts from one fixed moment, the anchor (the first reading of this
run, or a recording's start), no longer from the end of the last stop before
the right edge, and the CSV's and Copy values' "Seconds from start" count
from the same moment, so a row matches the axis and the cursor's chip; a time
label the edge would cut is left out (its grid line stays); a dropped
selection passes text values over and plots the rest as one step of the
history (`plotMany`), stopping only at the sixteen-curve limit. `TraceView`
gains `endValue(path)` (the reading at the
end pin), `chipColor` and `chipHeight` (the box's size is drawn on a chip),
`changeFound()` (emitted when `stepChange` finds its change), and, for checks,
`timeLabelRects` and `boxCaptionRect`; `WatchTraces.refusal(path)` is
invokable from QML. `TracePlot`'s Measure table says "At cursor", "At end" or
"Newest" over its first column and gives a state's reading there; it keeps a
Name column of nine body characters and shows seven, five or three figures,
the rest in the row's tooltip; its rows, like the chips, stop at a height and
scroll. Mean and Std dev show one decimal more than Min and Max. The end pin
has its own chip (`plotEndChip`). Copy picture takes the table or chips and
the graph (`plotPicture`) without the cursor. `notice` gains `noticeKind`
and `tell(words, kind)`: "Copied …", "Saved …" and a failed find leave after
5 s, refusals stay until ×. `dropWords(payload)` gives what a drop will do.

## The Plot's header in a narrow dock (November 2026)

`TracePlot`'s header now fits a 320 px dock instead of holding the whole Plot
at its own width. As the Plot narrows it gives way in a fixed order,
measured from the controls as the Watchlist's toolbar is: the zoom buttons
hide (the wheel, + and - still zoom); then 10 s | 1 min | 10 min | All fold
into one button showing the span, "1 min ▾", with the four in its menu
(`plotSpanButton`, `plotSpanMenu`; keys 1 to 4 still choose); then Follow
becomes an icon-only toggle, "Follow the newest reading (End)"
(`plotFollowIcon`, the new `ToolIcon` "follow"); and last the time axis
switch reads "Clock ▾" or "Start ▾", its accessible name unchanged. Back and
Measure always stay. `narrowStep` (0 to 4), `headerMinimum` and `spans` are
new. The graph keeps at least `graphMinimumHeight` (six rows): the chips and
the Measure table scroll before it shrinks below that. The pins' and the
cursor's chips step beside the axis switch, and a chip whose line is on the
plot area's last pixel shows (`onPlot(x)`).

## The Trend drawn by TracePlot (TR-2, November 2026)

`TracePlot.recording` draws a recorded run, the Trend: its words say so (×
"Remove from the Trend; the recording is unchanged", the axis "From run start
(s)"), a chip with no cursor gives the reading at the right edge of the view
(`TraceView.valueAtRight(path)`), nothing is dropped on it, and Follow, its
menu entry and the behind chip appear only while `writing`. `runName` names
the run in the graph's accessible name. `leading` and `trailing` take the
host's controls at either end of the header row. `emptyText`, `emptyHint`,
`waitingText` and `message` let the host word the empty, waiting and
over-the-graph states. In a narrow dock a recording's header gives way in the
live Plot's order (`narrowStep`, above): the leading controls keep their
width, the trailing ones give way after Follow's icon and before the axis'
words (`trailingGivesWay`), and Back and Measure stay. Below 400 px of height
the chips keep to one row and scroll.
`WatchTraces::appendRecorded(path, readings)` adds a run's newer readings to
a recorded path without copying the rest. The live Plot is unchanged.

## The Plot's numbers stacked in lanes (November 2026)

New, nothing removed. `WatchTraces.stacked` (L, or "Stack numbers in lanes"
in the graph's menu) draws each plotted number in a lane of its own, one above
another over the bool and enum lanes, with its own values, its leaf name and a
colour bar; it is the Plot's setting, kept by `capture()` and `restore()`
(`"stacked"`) and one step of the new `plot.stack` kind ("Stack the numbers in
lanes", "Put the numbers on one axis"), so `UndoHistory::kinds()` names one
more kind. Stacking needs 40 px a lane: while the Plot is shorter the numbers
share one axis again, and L says "Too many numbers to stack at this height.
Make the Plot taller or remove a curve." `TraceView` gains `stacked`,
`stackFits` and, for checks and hosts, `numberLanes` (each lane's path, rect,
valueRect, nameRect, low, high, labels and cursorY). While stacked, Auto fits
each lane to its own number; a value zoom or pan, a drag or the wheel over the
labels, and a box act on the lane under the pointer (the keys: else the
focused curve's, else every lane); A fits every lane and a double-click on a
lane's labels fits that lane; a click on a lane's name focuses its curve; Back
remembers the lanes' values; `valueAuto` is false while any lane is zoomed by
hand. `TracePlot` puts Auto (A) after the first lane's name while stacked,
and has no "Fitted to" chip then.

## A copy's state, the trees' marks and the two places' words (FL-1e, November 2026)

There are two places, the device and the project, and the Viewer now says
which. `FileViewer`'s footer begins with how the copy stands with the
device's file, then its size, format and path: "Same as the device's · read
12:04" (with the date when not today), "Saved in the project · 3 bytes differ
from the device's", "Written 12:10 · read back the same" or, in the warning
colour, "· 1 byte reads back different", "! The device's file changed after
12:04", "The device's bytes are not known", "Read-only · made by the device's
firmware", each followed by "· not connected" while the copy's device is not.
A file from disk has no state, only its size, format and path, and the
footer no longer says when the copy was loaded. The footer is a `RowLayout`
now (still `fileViewerFooter`, its whole line in `text`, the project's path
and the times in `details`, shown on hover), the state a label of its own,
`fileViewerState`. A change of the state is announced to a screen reader
(`Accessible.announce`); the first state of a file is not.

New on `FileViewer`: `deviceConnected` (the copy's device is the connected
one; follows `reloadable` unless the host sets it), `readOnlyNote` (the few
words after "Read-only · ", the host's), `stateKind`, `stateText`,
`saveCopy()`. New on `FileContent`: `referenceAt` (when the device's bytes
were read or read back), `savedAt` (the copy's last write), `savedDiffers`
(the saved copy against the device's bytes, edits not saved left out),
`deviceChanged` (a write found the device's file changed; until it is read
again; a host may set it), `localUrl()`, the signal `saved()`; on
`OpenFiles`, `fileSaved(localFile)`. `FileContent::Reference` gains `at`, the
time the bytes were read: code that brace-initialises a `Reference` adds it.

The words: Save in the project ("Save descriptor.bin in the project. The
device's file is unchanged."), Read again from the device (was Reload; shown
for a device's file only, "(not connected)" when it cannot), Save a copy as…,
which writes what the tab shows, edits not saved included, through the
viewer's own dialog. It replaces both "Save as…" and "Save the edited bytes
as…": the `⋯` menu no longer emits `saveAsRequested`, which stays declared for
hosts that connect to it, and the menu item `hexSaveCopy` is gone. The hex
state line reads "Saved in the project · 1 byte differs from the device's";
"here", "locally" and "on this computer" read "in the project" in the tool
tips, the discard question and an upload's "nothing in the project records".

`DeviceFilesModel.copyFolder` names the device's folder in the project; each
file's `copyDiffers` then counts the bytes its copy there is saved
differently from the device's bytes as read, with `copyReadAt`, and
`refreshCopies()` compares them again. `DeviceFileRow` shows a `≠` after the
name in the info colour, its words on hover ("The project's copy differs from
this file as read at 12:04: 3 bytes. Open it to write or restore.") and in
the row's spoken name. It adds two required properties, `copyDiffers` and
`copyReadAt`: a host's own model for the row gives both.

`DeviceBytes::compare(localFile, devicePath)` is that comparison, kept until
the copy or a record changes (`DeviceBytes::changed()` says a copy was
written, as `FileContent::save()`, a download and `copyFile` do);
`DeviceFileTransfers::copyState` now reads it. `DeviceBytes::devicePathOf` and
`DeviceFileTransfers::devicePathOf` give the device's path a copy's record
names, so a host opens a copy from its project tree as that device's file -
the same document as from the device. `DeviceFileTransfers::deviceFolderFound`
gives the connected device's folder without making or renaming it.

## A descriptor that is not the connected device's (FL-1f, November 2026)

`FileContent` gains `fingerprint` and `referenceFingerprint` (the descriptor
fingerprints in the copy's header and in the device's bytes as read, "0x" and
16 digits as `DescriptorContent` writes them; `descriptorFingerprint(bytes)`
reads one) and `connectedFingerprint` (the connected device's, from the
codecs' context), with the signal `contextChanged`, which
`OpenFiles::contextChanged()` now sends each file. A descriptor from a device
that is not the connected device's shows "This descriptor is not the
connected device's (3f2a… against 9b10…)" over its view
(`fileViewerOtherDescriptorBar`) with Read again from the device; while its
device is connected and the bytes it was read from are another fingerprint,
the state line says the device's file changed after that read.

`DeviceFileTransfers::keepOtherDescriptor(deviceFolder, versionFolder)` keeps
the project's copy of the descriptor, with its record, as a device version
under `versionFolder` when its fingerprint is not the connected device's -
once for each fingerprint - and leaves the copy itself as it is. A downloaded
descriptor is checked against the one read at connect: one of another
fingerprint ends its row "… · its fingerprint 0x… is not the one read at
connect (0x…): connect again" and keeps it (`descriptorNote`).

## The Watchlist's leftovers of WL-3b and WL-4d (WL-8, November 2026)

- A number out of range is said in the row's form: "“65536” is out of range
  for u16. Enter a number from 0 to 65535 (0x0000 to 0xFFFF)." and, on a row
  shown in hex, "... from 0x0000 to 0xFFFF (0 to 65535)." `watch_format::encode`,
  `fromHex` and `range` take an optional `WatchNumberFormat form` (Original by
  default); the dynamic provider passes the row's own form, or the Watchlist's.
  The sentence changed from "...: enter 0 to 65535 (...)" to the one above.
- An enum's choices in the row editor follow the row's form: on a row shown
  in hex they read "Idle (0x00)". The model now puts the row's own code first
  when no choice is it: by its name when the type has one past the choice
  limit, else "Unknown (5)". The unknown code is "Unknown (5)" everywhere in
  the Watchlist (`watch_format::text`, `WatchlistModel::formatValue`), no
  longer "5 (unknown)". The Inspector's own value text (`DynamicModels`) is
  unchanged.
- Polling resumes by itself when the same device comes back.
  `DynamicWatchlist::resumes()` holds polling the operator started and that
  nothing but a lost link stopped (not `stop()`, `clear()`, or a failure while
  the device is still there); `forgetResume()` drops it. The dynamic provider
  remembers the descriptor fingerprint polling was started on and begins
  polling again when a device with that fingerprint is attached; another
  device forgets it. While away, the status says "polling resumes when this
  device is back"; a read drained after the link went now says the same
  no-device line, not "Stopped - accepted read drained".
- The "+" row works with no device: `addWatchPaths` keeps every well-formed
  path as a row by its path (one step, `offline: true` in the answer) that is
  read on a device that has it; `checkWatchPath` answers "missing" with "No
  device. Enter keeps it; ..." or "watched" for a path kept already.
  `DynamicWatchlist::PathResolution` gains `offline`.
- A group whose name holds dots ("power.meter") is read as the longest known
  group a path starts with, then the Field: `resolvePath`, `pathCandidates`
  ("power." offers "power.meter." and power's own Fields) and a kept row's
  saved binding.
- Undo of rows removed while offline was already done by UR-1 (One history
  for Undo and Redo); nothing changed for it.

## The Plot's header holds its step while a host's words change (November 2026)

`TracePlot`'s header folded and unfolded on every change of a host's words
near a threshold: the Trend's tag in `trailing` ("Recording", "5 reads not
saved", "6 reads not saved"...) or Follow coming and going moved the spans
between "10 s | 1 min | 10 min | All" and "All ▾", and the header row and the
chip row under it jumped on each update. The give-way step now has
hysteresis: it folds at once when the controls no longer fit, and unfolds
only when the Plot's own width changes (and once at completion and 300 ms
after it, as the start-up settles). `narrowNeed` is the new read-only step
the controls need now; `narrowStep` is the step shown and is no longer a
binding, so a host must not assign it. `trailingGivesWay` holds with it, and
`trailingNeedsToGo` is what the controls need now.

## One commit rule for the value editors; the cell editor shows its whole value (November 2026)

Every value editor now follows one rule: the Batch's "+" field, the Batch
item's request and write cells and Details' cells (`ValueCell`), and the
Watchlist's row editor.

- Enter commits, and so does focus going elsewhere: a click away, or Tab.
  Escape cancels and puts back the value the editor opened with.
- Text that is no value is never dropped in silence. Enter keeps refusing it
  as before. On focus loss the old value stays and the editor's own caption
  or status line says why, in Enter's words.
- The text the editor opened with commits nothing: no write, no undo step.

Per editor:

- `ValueCell`: a click away keeps the value as Enter does (unchanged). New:
  closing with text that is no value shows "Not changed: <takes>" in the
  caption under the closed cell (`refusal`) until the cell opens again or is
  `reset()`. `takesText` is `takes`, or "Enter a value of type <type>.". A
  text equal to the row's `editorText` no longer calls `setText`.
- `ValueCell.editorRoom` (new, default 0): how far left of the cell the
  editor may grow over the owner's spare room. While open, the text field is
  its whole text and the cursor wide (TextMetrics in the fixed face), between
  the cell's width and the cell's width plus `editorRoom`. Its right edge
  stays on the cell's, and a text that fits shows from its start. Details
  gives it the Name column's room, short of the name's first characters, so
  "3.14159274" no longer reads ".14159274". The choice combo follows the same
  rule. It is as wide as its widest choice ("false (0)", "Active (0x02)") with
  the arrow, measured over every choice in the list's bold weight, and its
  list is never narrower than that. A host that gives no room keeps the
  combo in the cell when the choices fit.
- Watchlist row editor: focus leaving the editor (a click on another row or
  anywhere else, or Tab past its own buttons) writes to the device, as Enter
  does, under the same Allow changes rule. Text that is no value, or an empty
  one, writes nothing, and the status line (`watchWriteOutcome`) says "Not
  changed: <Enter's refusal>". That line outlives the click's own change of
  row (`writeRefusalLeft`) until the next edit starts. Enter with the text the
  editor opened with now closes it without writing; the Write button still
  sends the value once again.
- Batch "+" field (`PathAddRow` with `enterAdds`): focus leaving it with a
  line that names one endpoint adds it, as Enter does. A line that names
  nothing stays in the field with its line saying why. Escape, with the
  suggestions shut, now empties the field before leaving it. The Watchlist's
  "+" row (no `enterAdds`) is unchanged. A click on a Batch item now takes
  the keys to the list, as a click on a Watchlist row does.

### A Service's Request keeps its rows over the Response; one form for types

- `EndpointPanel`: when a Service's Request stands over its Response (one
  column, a narrow dock such as the Batch item's pane), the Request's minimum
  height is now its rows' whole height: its headings, the table's header and
  every row (`valueTree.contentHeight`). The Response heading starts below the
  last request row and no longer covers the "factor" row of a two-value
  request. Side by side, or with no response, the minimum is three rows as
  before. In a dock too short for both, the panel still overflows at its
  bottom: it does not scroll yet.
- The value models (`DynamicModels`' `ValueModel`, which feeds Details'
  values and a Service's Response) name scalar types in the short form the
  Request and the Device tree already use: `u8 i8 u16 i16 u32 i32 u64 i64
  f32 f64`, and `enum (i16)`. They were `uint8 ... float64` and `enum (int16)`.
  A host that compares the `typeText` role with the long names must use the
  short ones. The Inspector's device check does.

### The Batch item pane scrolls; an edit back to its value is no step

- `EndpointPanel` has a new `scrolls` property (default false). When true its
  content lives in a Flickable with a vertical scroll bar shown as needed, and
  a Service's Request and Response each keep every row's height (one column or
  side by side), so a dock shorter than both scrolls instead of overflowing at
  the bottom. `BatchPanel` sets it on the item pane; Details is unchanged.
  The scrolling area is `endpointBodyScroll`.
- Typing a value and then the value the cell had when it was entered leaves
  no step in the UndoHistory (a step merged back to where it started is
  dropped; `tests/dynamic_batch` now holds this); a real change stays one step.

## Details and the Batch pane as a tree; the Watchlist edits in place; the cell editor closes on Enter (November 2026)

- `EndpointPanel` draws its value tables as a tree: one root per table (a
  section heading, or the Field's own root row, open by default), a chevron and
  indent guides, one indent step per table (16 px, down to 8 px when the
  deepest level needs its 80 px), folded branches that show their values
  (`{Gain 1.5, Enabled true, ...}`, `[0, 0, 1, ... 64 items]`), keys (Left,
  Right, `*`, Enter, Shift+F10) and a row menu (Expand all under, Collapse all
  under, Collapse all). The root row's name is the Field's last path segment;
  a nested struct's name is no longer bold.
- Fold memory: `EndpointPanel.foldMemory` / `foldScope`. Details keeps the folds
  per selected endpoint; `BatchPanel` owns one `FoldMemory` for its life and
  scopes it by item uid. New `FoldMemory.qml` (exported with the module).
- A provider's value models should offer the new `ValueModel` roles: `path`,
  `summaryParts`, `summaryKind`, `itemCount`, `unsentCount`, and `pathOf(index)`,
  `indexOfPath(path)` and `deepest`; a model without them still draws, without
  summaries, memory or the compressed step. A branch's `unsent` is true when any
  value under it is. The "3 children" text is gone from aggregate rows.
- Arrays longer than 128 elements show ranges `[0...127]`, `[128...255]` (each
  folded, fetched when opened) instead of "Load next 128"; their paths are
  `Samples[128...255]`; an element's path stays `Samples[129]`.
- `ValueCell`: Enter closes the editor and leaves nothing selected (the table
  behind it no longer opens the cell again); the "Encoded" caption is one line
  across the row (`captionRoom`, `captionRightRoom`, `restRoom`) with the exact
  value and its bits in its tooltip (`3.1415927410125732 · 0x40490FDB`); the
  Value column's width is measured from the text and follows the pane's width;
  new draft mode (`commitText`, `checkText`, `note`, `noteDetail`,
  `openOnClick`, `listOpensOnBegin`, `changed`, `extraDescription`,
  `editorWidth`).
- `WatchlistPanel` edits in place with `ValueCell`: no two-line editor, no
  "Write all" (`watchValueWrite` is gone); Enter, Tab, a click away or a choice
  writes, Escape and an unchanged text write nothing; a member's write is
  announced on one quiet line ("Writes all 3 members of Config."). Gone object
  names: `watchValueEditor` (now `scalarEditor`), `watchValueChoice`
  (`valueChoice`), `watchValuePreview`, `watchValueError`, `watchWriteScope`,
  `watchValueEditorToolTip`, `watchValueChoiceToolTip`, `watchEditButton`.
- The panel's row-count bumps (`valueModelRevision`, `responseModelRevision`)
  follow `rowsInserted` / `rowsRemoved` one turn later.

### The Plot's later list: Measure tooltips, warnings, pins, gaps, keys

- Measure: the Δ, Mean, Pk-pk and Std dev titles carry a tooltip saying what the
  column is. The range caption ends with "· 2 failed reads" when reads failed in
  the range. A line (`plotMeasureTrimmed`, Theme.warning) says "Readings before
  12:01:02 are no longer kept; measured from there." when a pinned reference is
  older than the readings kept. A Measure row takes focus with Tab, and the Menu
  key (or Shift+F10) opens the chip menu there (Go to minimum / maximum).
- `TraceView::measureRange()` also returns `failed` and, when the pinned range
  starts before the oldest reading kept, `keptFromUtcMs`. New invokable
  `gapCaptionAt(x)` and properties `hoverGap` / `hoverGapX`: a gap band too
  narrow for its caption says "Watchlist stopped 14:14:41" in a tooltip.
- The graph menu groups Pin reference here, Pin end here, Remove end, Remove
  reference (new item `plotMenuUnpinEnd`). "Pin end here" works without a
  reference: it pins one first, as Shift+click does. The menu is taller by two
  separators and an item. `plotSaveDialog`'s title is "Save the values from the
  reference to the end" while both pins are set.
- A bool or enum chip shows no Δ at all with a reference (it showed "Δ –" where
  no reading existed). When the reference and end chips would collide, or would
  not fit beside the axis switch (320 px), one chip, the end's ("Δ 0.4 s ·
  14:14:17.875"), stands for both.

### A dropped struct or member is one Batch item, the Field

- `addBatchPaths` maps every path to the Field that holds it, keeps the first
  appearance of each Field and adds one item per Field: a struct, any of its
  members, or the struct with all its members is one read. A group named as a
  path adds one item per Field in it. Commands and Services stay one item each.
- New `DynamicConfiguratorProvider::batchItemCount(lines)` gives that count;
  the Batch list's drop notice uses it ("Drop to add 1 item to the Batch")
  where it exists and falls back to the number of paths.

### A curve of another run has its own anchor (Trend, From another run)

- `WatchTraces` keeps an anchor per recorded path: `setRecordedAnchor(path, {originNs, utcMs})`
  (a zero anchor takes the path back to the shared one), `recordedAnchor(path)`,
  `shiftNs(path)`. `setRecorded` and `appendRecorded` still take readings as their run
  recorded them; `readings(path)` holds them where the axis puts them, so every reader
  (the cursor, Measure, the reference and end pins, find, the CSV, box zoom, Back, the
  lanes) sees one time base without knowing about anchors. A path with no anchor of its
  own is untouched, so the live Plot, where every curve shares the session anchor, behaves
  exactly as before.
- `setAxisFromStart(bool)` (default false, the Plot's time of day) says how a curve with an
  anchor of its own is placed: counted from its own start, lined up with the run shown, or
  at its own clock time. `TraceView::setFromStart` and `setTraces` set it, so the switch
  at the bottom right moves such curves with no other wiring. Changing it, or `setAnchor`,
  moves the stored readings by the difference in one pass.
- `lastReadUtcMs(path)` gives the time on the curve's own run's clock. The CSV's time of
  day column and Measure's "at" times of a curve of another run are, on "From run start",
  the shown run's clock at the aligned moment; on "Time of day" its own.

## Details: one row per member before a read

- The definition table that Details (and any pane whose provider offers
  `definitions`) shows before a Field is read had two defects after PR #143:
  the members listed twice after a second selection, and no root row.
- Cause of the doubled rows: a filter change in the provider's definition model
  under a TreeView that has rows open leaves the TreeView's flattened rows behind.
  `EndpointPanel` now makes the table again for every selection
  (`metadataFresh`), and a table made that way has its Field row opened and
  laid out by `openDefinitionRoot`.
- The table is rooted at the Field's parent, so the Field's root row
  ("Config", `struct (3)`, "-" in Value) shows, open, with its members folded
  below it. The Type column shows as in the value table.
- No API change. New check: `tests/qml_layout/MetadataTree.cpp` selects a
  struct Field, another Field, the struct again and once more, on the Details
  pane and on a pane with a host's fold memory (the Batch item's), and asserts
  one root plus three members and the Type column each time.

## Trend: a data update never undoes the user's time zoom

- No API change. `TracePlot`/`TraceView` state for the time axis (`showAll`, `spanSeconds`,
  the held right edge) is changed only by the user: wheel, drag, box, keys, presets, Back,
  Follow, or a host choosing another run (`choosePreset`). `WatchTraces::setRecorded`,
  `appendRecorded` and `setRecordedAnchor` never touch it.
- qml_layout now holds this: after a wheel zoom from All, on a recording and on an overlaid
  curve an hour away, setting and appending readings again leaves the span and right edge
  as they were, and a step sideways still pans.
- Known, left to the gesture redesign: at All (or a span longer than what is kept) the
  right-edge clamp in `TraceView::hold` leaves a sideways drag nowhere to go.

## Plot and Trend: drag, wheel and axes move and zoom; All is never a lock (November 2026)

How the user pans, zooms and fits the graph, on the live Plot and on the Trend, after
QCustomPlot's habits. The design is the designer's "Graph interaction" spec of 17 November.

- **Mouse.** `TraceView` now takes the left, middle and right buttons.
  - A left drag in the graph moves the picture; how it starts picks the axis: sideways the
    time, up or down the values, diagonal both. The other axis joins once the pointer has
    gone 24 px along it. A press stays a click (and pins) only within 4 px either way, so a
    vertical drag no longer pins a reference.
  - A middle drag moves both, no lock. A right drag zooms to a box, as Ctrl and a drag do;
    a box under 8 px wide zooms only the values and keeps Follow ("3.10 tall").
  - Over the value labels a drag, the wheel and a double-click act on the values; over the
    time labels on the time. A drag across the time labels, up or down, stretches or
    squeezes the time about the press (a hundred pixels double or halve it): the owner's
    "a drag on the time axis zooms X".
  - A double-click in the graph, F, or the graph menu's "Fit all" fit everything: All,
    following where Follow is offered, every value fitted, no curve focused; one step back,
    which brings the focus back too. A double-click puts back the pins its first click
    moved. A double-click on the time labels is All.
  - Esc during a press cancels it: the view as it was at the press, no step back. A grab
    lost mid-gesture keeps a move where it got to and drops a box. A second button, and the
    wheel, are ignored while a button is held.
- **Wheel.** Alone it zooms the time about the pointer; Ctrl the values; Shift, Alt or a
  sideways wheel move instead (a tenth a notch); Ctrl+Shift moves the values. The handler
  reads whichever delta came, fractional notches in proportion, a run as one step back. A
  `ZoomNativeGesture` (macOS, Wayland pinch) zooms the values as Ctrl and the wheel. The
  wheel is always accepted over the view.
- **All is a starting view, never a lock.** `hold()` keeps the right edge between the oldest
  reading kept and the newest plus one span, so a drag at All, or with a span longer than
  what is kept, moves at once, and the picture may run into time with no readings until one
  reading is left in view. Any time move by hand at All leaves All for the span of
  everything kept (the span button reads it); Space and H keep All. Zooming out at All
  (wheel, minus, the header's button) changes nothing and leaves Follow as it was. Panning
  far back now stops the right edge at the oldest reading, no longer the left edge; Home
  still puts the oldest reading at the left edge.
- **Auto** never narrows while a button is held or a run of wheel steps goes on (600 ms), and
  narrows at once when it ends. While a button is held the value-label column keeps its
  width, so the plot never slides under the pointer.
- **Stacked lanes** each have their own "Auto" chip (`plotLaneAuto_<path>`, after the lane's
  name); the shared "Auto (A)" chip is for the shared axis only.
- **API.** `TraceView`: `fitAll()`, `autoLane(path)`, `followable` (Space and H toggle only
  where Follow is offered; `TracePlot` binds it), `hoverRegion` ("graph", "values", "time",
  "laneName", ""), `valueLow`/`valueHigh` (the shared axis), `boxCaption`, `manual` in each
  `numberLanes` entry, and the signal `contextMenuRequested(QPointF)`. `TracePlot` opens its
  graph menu from that signal; its right-button `TapHandler` is gone. A host that drew its
  own menu on the graph should use the signal.
- **Cursor shapes.** A cross on the graph, ↕ on the value labels, ↔ on the time labels, a
  pointing hand on a stacked lane's name, a closed hand while the picture is dragged.
- **Words.** The empty Plot says "On the graph: drag to move, wheel to zoom, double-click to
  fit all." Each axis has a tooltip; the graph menu adds "Fit all" (F) and "Fit values" (A);
  Follow's tooltip and description, and the graph's description, name the new gestures.
- qml_layout: the TracePlot check runs every one of the spec's 43 checks with real mouse and
  wheel events through the window, on a live fixture, on the Trend's recording and on its
  overlaid runs.

## Details and the Batch: one layout from the top (November 2026)

The Details layout spec: one stack from the top at natural height in one
scroll, every table's whole structure with "–" for values not read or called
yet, the state said once on the status line, and the action's result seen.

QML, `EndpointPanel`:
- The pane has no padding; blocks stand on L and R (`Type.padding`), fills
  span the pane. Title row, line 2, status line, refusal strip, then each
  section: its heading row (the section's name in the Name column's place, or
  "Name" for a Field), its table, its footnote. `Type.sectionSpacing`
  (`groupSpacing * 2`) between sections. The Request is always above the
  Response; the side-by-side arrangement and `minimumTableWidth` are gone.
- One scroll (`endpointBodyScroll`). Each table sits in a slot as tall as all
  its rows (`valueTableSlot`, `responseTableSlot`, `metadataTableSlot`); the
  TreeView is a window over its slot, as tall as the part in view, moved and
  scrolled with the pane, so only the rows in view have delegates (the spec's
  fallback: at full height "*" on 2,000 rows took 4.7 s; as a window, under
  100 ms). Keys and an opening editor bring their row into view.
- Removed: `emptyValueLabel`, `emptyResponseLabel`, the "Waiting…" labels,
  `valueSectionHeading` and `responseSectionHeading` (the heading rows are
  `valueTableHeader` and `responseTableHeader`, each with `tableHeadingName`,
  `tableHeadingValue`, `tableHeadingType`, `tableHeadingRule`). A section with
  no values shows its heading alone and one quiet line: `noArgumentsLabel`
  ("No arguments." / "No request values.") and `noResponseLabel` ("No
  response values."). `valueSectionCaption` and `responseStaleNote` are
  footnotes under their tables. `emptyEndpointLabel` is a line where the
  title would be.
- New properties: `progressShown` (default true; the Batch's pane sets false),
  `reducedMotion`, `statusFlashes` and `statusFlashing` (read-only, for checks).
  Kept for hosts, now without effect: `framed`, `scrolls`, `emptyResponseText`.
- No row is current until the user makes one; the fold memory restores only a
  row the user made current (`FoldMemory.hasCurrent`). Tab into a table makes
  its first row current. `restoreFolds` no longer makes a Field's root current.
- Busy words on the pressed action ("Reading…", "Applying…", "Executing…",
  "Calling…"), each button as wide as its longer word. When an action ends
  the status line's time flashes once (`endpointStatusTime`, 600 ms) and the
  values that changed flash once in their cells (`ValueCell.flash()`,
  `updated`, `flashes`); not with `reducedMotion`. "–" reads muted.
- Line 2 no longer says "no arguments": "Command · ()", "Service · () -> ()".

QML, `BatchPanel`: header and an always-shown status line (the error glyph on
failure, never the warning colour; the time flashes when a run ends); list and
pane side by side from 720 px, the list `clamp(width / 2, 320, 520)` wide and
a 1 px handle; the list's header row "#, Operation, Item, Outcome"
(`batchListHeader`); the item's path in the application font, its group
muted; the Outcome column from the new `outcome` role; the "+" row directly
under the last item; no ListView highlight (the row draws its fill); Execute
Batch says "Sending…" while a run is in flight; `reducedMotion`.
`PathAddRow` gains `plusX`, `plusWidth`, `plusAlignment` and `textX`.

C++:
- `ValueModel::resetShape(schema, type, Section, shown)`: a structure-only
  state - rows from a type alone, "–" (or the given texts) in every value,
  nothing editable, nothing borrowed. `shape` (property), `shownTexts()`,
  `noteUpdate()` / `dropUpdate()` and `UpdatedRole` ("updated": the value
  differs from the one shown before the action that just ended),
  `setSection(std::optional<Section>)`.
- `EndpointModel::setSchemaSource(...)`: a Field's members for its definition
  where no previews give the schema.
- `DynamicConfiguratorBinding::setSchemaSource(...)` / `schema()`: a host
  without previews or a Batch source gives its admitted schema, before its
  providers are made (the dynamic example now does).
- `DynamicConfiguratorProvider`: a Service's response shows its structure
  before a call; a Field not read keeps no rows and Details shows its
  definition, members included. The tables stay as they were while an action
  runs (a read no longer clears the values; Apply, Execute and Call keep a
  structure-only copy). A failed read or call keeps the values from before,
  stale, with "From the read at …" / "From the call at …". New status words:
  "Read 22:35:47 · took 9 ms", "Executed … · took 4 ms", "Executed … ·
  accepted · took 4 ms", "Read failed … · <why>", "Write failed …",
  "Execute failed …", "Call failed …". `serviceResponseEndpoint` is unchanged.
- `BatchItemDetails`: `definitions`, `definitionRootIndex` and `valueNote`;
  the item pane's words ("Not read yet · Execute Batch reads it", "Read
  14:02:11 · in the Batch", "Changed since the run 14:02:11", "Refused
  14:02:11 · arguments refused").
- `DynamicBatch::status()` is never empty ("Add Fields, Commands and Services;
  Execute Batch sends them in one request, in order.", "Not executed yet"),
  and says a run as "Executed 14:02:11 · 3 of 3 done", or "· item 3 refused
  its arguments" (`DynamicBatch::why`, `itemFailed`). A single `add()` no
  longer sets "Draft - Execute sends one ordered Batch". `BatchListModel`
  gains `OutcomeRole`; `BatchRow` gains `startsFrom`. The selected item's
  tables stay while the Batch runs, and a Service's response from a run whose
  request changed since is stale ("From the run at 14:02:11; the values
  changed since.").

Checks: `tests/qml_layout/DetailsLayout.cpp` (the spec's 16 checks and the
feedback's, at the default body and at 125 %, with the screenshots),
`tests/dynamic_qml_configurator` (a struct Field's first and second Read
through the real provider, from its definition with and without its members;
a Service's response before a call, busy words, the flashes),
`tests/dynamic_batch` (the status, outcomes, response structure and the
tables kept while a run is in flight), `tests/endpoint_previews/ui.cpp` (a
slow device's busy words over TCP, "took N ms" after).

## The Device tree: each kind told apart, types always shown, find in place (November 2026)

The Device tree design (18 November 2026, with the owner's decisions of that
day and of 20 November): a glyph and a weight for what each row is, the Type
column in the fixed face at one x and never hidden, counts in words,
indent guides with the current branch brighter, a rule above Commands and
Services, and a find that filters the tree in place.

QML, `EndpointTreePanel` and `EndpointTreeRow`:
- A host that shows the Device tree (alone or in `Configurator`) over its own
  model calls `telemetry::ux::registerQmlTypes()` before loading QML: the
  tree now uses two of the module's C++ types, `TreeFilter` and `ToolIcon`
  (through the new `KindIcon`). A host whose provider holds an
  `EndpointModel` (the Dynamic provider, `QtConnectionBinding`) has them
  registered by the model.
- Every row has a kind glyph (`kindIcon`, a `KindIcon`) in a 16 px slot after
  the box slot: a folder for a category or a group, `{}` a struct, `[]` an
  array, a ring a scalar or an enum, an arrow a Command, two a Service.
  Categories and groups DemiBold, everything else Regular. The row takes
  `kind` (the model's `kind` role; without one it is worked out from the
  depth, `isEndpoint`, `previewChild`, `category` and the type), `category`,
  `pathText`, `typeNames`, `matchText`, `matched`, `guideLevel`, `guideFrom`
  and `guideTo`, and says `shownKind`.
- The row's geometry: no gap after the chevron (`spacing` 0 in table mode),
  the name at the box slot + `Type.iconSize` + `Type.spacing`
  (`64 + 16 × depth` from a dock's edge); the right edge is the scroll bar's,
  the panel's padding the margin on both sides. `nameStart` is
  `Type.padding + Type.indent * 3 + Type.rowHeight + Type.iconSize +
  Type.spacing`.
- Type column: as wide as `EndpointModel.widestFieldType` (a model without
  it: the widest type a Field's row has shown), 2 to 9.6 body heights, and
  never hidden. rw gives way first (the name keeps 7.2 body heights), then
  Value narrows to its least, then names elide in the middle down to
  `Type.nameFloor` (new, 4 body heights), only then a type elides right, row
  by row, with its tooltip. A type runs on over a blank rw cell and moves
  left into its own row's room. Previews off, the column is always W.
- Counts in words on categories too: "72 Fields", "3 Commands", "1 Service"
  (`countText(count, category)`; the depth argument is gone).
- Indent guides (`indentGuide`, outlineVariant; the current branch's
  outline) and a 1 px `categoryRule` on the top edge of every category after
  the first. Hover `Theme.stateHover`; a selection without the keyboard
  `stateSelectedInactive` with the row's text as at rest.
- rw on every row of a Field, its values included (the owner, 20 November):
  `EndpointModel` gives a value inside a Field its Field's `readable` and
  `writable`.
- Accessible name in words: "Config, Field, struct with 3 members, read and
  write", "measure, group, 5 Fields". The name's tooltip: the path, then the
  row in words, then an enum's names.
- Find filters the tree in place: the tree's model is a `TreeFilter` over the
  provider's `endpoints` (`endpointTreeFilter`); `sourceOf(index)` and
  `shownOf(index)` map between the tree's rows and the provider's. The
  provider still gets and gives its own indexes; a host that sets the tree's
  `selectionModel` current index maps it with `shownOf`. Groups, Fields,
  Commands and Services are found by name or path ("/" reads as "."); the
  values inside a Field and the categories are not. The matches' parents
  open, the matches stay folded, the matched run is marked (info, underlined).
  `endpointSearchStatus` says "4 matches", "2 of 4 matches", "Nothing matches
  “volt”." with `endpointSearchClearLink`. Enter in the field makes the next
  match current and selected (Shift+Enter the previous, wrapping; F3 and
  Shift+F3 from the tree) - it no longer watches the first; Down enters the
  tree at the match; Esc clears it and restores what was open before, the
  current row kept and in view. Removed: `endpointSearchResults`,
  `endpointSearchResult`, `endpointSearchWatchCheck`, `searchResults`,
  `searchRunning`, `searchLimited`, `searchGeneration`, `searchLimit`,
  `enterPending`, `activateFirstResult`, `searchEnter`, `enterHint`,
  `scheduleSearch`, `scanSearch`, `cancelSearch`. New: `findText`, `finding`,
  `findCount`, `findStep`, `findStatus`, `applyFind()`, `stepFind(delta)`.
  The header stays during a find, and previews go on for the rows in view.
- Keys: Right opens a folded branch and on an open one steps to its first
  child; Left closes an open branch, else steps to the parent; `*` opens every
  container under the row (a struct or array Field all its values); `-`
  closes everything under it; Home and End; Enter on a category or a group
  folds it, on a Field, Command or Service opens Details. The row menu adds
  "Expand all under\t*", "Collapse all under\t-" and "Collapse all"
  (`treeMenuExpandAll`, `treeMenuCollapseUnder`, `treeMenuCollapseAll`).
- `reveal(index, current)` brings a row into view, opening only the path to
  it; a selection made elsewhere (`selectedEndpointIndex`) is revealed and
  made current. What is open survives a reconnect: the panel keeps the open
  branches and the current row of every descriptor seen in the session
  (`foldMemory`), and `openOnLoad` applies only to one never seen.

C++:
- `EndpointModel`: `KindRole` (`kind`: "category", "group", "struct",
  "array", "value", "command", "service"), `TypeNamesRole` (`typeNames`, an
  enum's names), `widestFieldType` (property), `indexOfPath(path)` (names
  from the root joined by "/": "Fields/device/Config"; fetches a Field's
  values on the way). A value's detail reads "f32 · 4 bytes", no type id.
- `TreeFilter`: a QML element (`TreeFilter { sourceModel: ... }`, roles found
  by name), `count`, `found()`, `nameOf()`, `namePath()`, `sourceAt()`,
  `value()`; `mapToSource`/`mapFromSource` give none for another model's
  index instead of a warning. The descriptor view's use is unchanged.
- `ToolIcon`: "group", "struct", "array", "value", "command", "service".
- `schema_text::typeText` reads an enum as "enum (3)" (was "enum Off, Low,
  High"), in the Descriptor and Values views and the Watchlist too;
  `schema_text::enumNames` gives the names.
- `Type.nameFloor`. `EndpointPanel`: the Field's root row is Regular.

Checks: `tests/qml_layout/DeviceTreeKinds.cpp` (the design's checks 1-14 over
a real `EndpointModel` of the demo device, screenshots
`device-tree-kinds-280.png`, `-420.png`, `-filter.png`), `TreeActions.cpp`
(Enter, Space, Down and the menu with the find in place; a model without a
kind role), `main.cpp`, `SearchProviders.cpp` and `Bulk.cpp` (the find in
place), `DetailsTreeChecks.inc` (the root row Regular), `tests/theme_contrast`
(info on the row fills, textSecondary on a quiet selection).

## The Watchlist: values that say what they are, writes that say what happened (WL-9, November 2026)

The Watchlist design of 20 November 2026 (with the owner's decisions and the
designer's review of that day), and the Device tree design's leftovers for the
Watchlist and Details trees.

QML, `WatchlistPanel`:
- A host calls `telemetry::ux::registerQmlTypes()` before loading the panel:
  its tree shows each row's kind with `KindIcon` and its lines use `ToolIcon`.
  A provider with an `EndpointModel` (the Dynamic provider) registers them.
- Rows: the pane has no horizontal padding; fills, stripes and the header
  rule span it; text stands on one left line (`Type.padding`), the toolbar
  ends on R (the scroll bar's edge). Every column stands at one x on every
  row: `valueX`, `typeX`, `accessX`, `statusX`, `removeX`, `groupRight` (the
  column group's right edge) and `nameXAt(depth)`. The Name column stops at
  `nameCap` = max(widest name + `columnGap`, 24 body heights), so in a wide dock
  the values stay beside their names, × follows the last column and the spare
  room lies after it. Give-way on the deepest row shown: rw, then Status to its
  glyph, then names to `Type.nameFloor`, then a row's type at its right. Type
  never hides (the 40 px and hidden steps are gone). Removed: `typeFull`,
  `nameRoom()`; new: `nameSeen`, `deepestSeen`, `noteName()`, `fillValueX()`,
  `typeLeast`.
- The tree: a kind glyph (`kindIcon`) after the chevron, the name at
  `42 + 16 × depth`; DemiBold only on groups; indent guides (`indentGuide`,
  the current branch's in `outline`, `guideLevel`/`guideFrom`/`guideTo`); a
  group's count right-aligned on the column group's edge, "· N changing" when
  folded. rw on every row of a Field, its members and elements included, in
  the Field's colour (`watchRowAccess` has a `text`); its tooltip says "written
  with all of Config".
- Values: a bool or an enum as its word and its code in two tones
  (`watchValueWord`, `watchValueCode`), right-aligned on the column's edge in
  every format; the word elides, the code never. Text values stay left.
- Line 2 (`ValueCell`'s caption) is whole: the row is 22 + 3 + its laid-out
  lines + 4 px, it wraps up to three lines from the name's x and never reaches
  the focus frame.
- Commit rules: Enter (and Ctrl+Enter) on text that is no value keeps the
  editor open, border and line 2 in `error`, announced; Esc, Tab, Shift+Tab
  and a click always leave. Leaving with such text holds it in the row. Tab
  opens the next editable value even while the first write runs; a commit
  while a write runs is held with why.
- A held text: struck in `error` with the `ErrorGlyph`, its reason and what
  the device holds under it; F2 opens it selected; Esc on the row
  (`dropRowHeld`) or the row menu's `watchRowDropHeld` lets go. A folded node
  puts the glyph before its summary. A provider without `holdWatchText` keeps
  it in the panel (`localHeld`, by path).
- A write: the typed value quiet while it runs (`valuePending`, a
  `ProgressLine` after 400 ms), one flash on a confirmed read-back, the
  warning glyph (`watchReadBackGlyph`) when read back otherwise, the typed
  value in italics when not read back.
- One last-action line: `watchWriteOutcome` (in `watchWriteLine`, with
  `watchWriteGlyph` or `watchWriteWarning`, the time flashed once:
  `writeTimeFlashes`) and `watchNotice` share a place; the newer event shows
  (`lastEvent`). The pace sits in the toolbar after the interval while it fits
  whole (`paceInBar`); the warning glyph precedes it when behind.
  `watchStatusLabel` names whichever of the two places shows it.
- The change mark (`watchChangeMark`): a value whose reading changed is `info`
  with a 2 px line at the row's left for a second; never on the edited row, a
  held one, a stale one, an open group or the user's own write.
- `reducedMotion`: no flashes, a still progress line.
- `writeRow(item, text)`, `holdRowText(item, text, reason)`,
  `dropRowHeld(item)`, `noteChange(at)`, `markClock`, `markSize`.
- Format tips: Original "as the type means it (0.1, Idle (2), false (0))", Dec
  "every digit a float holds (0.1 shows as 0.100000001); integers and codes as
  Original", Hex "the bits (0x3DCCCCCD, Idle (0x02))".

QML, `ValueCell`:
- `valueWord`, `valueCode`; `heldText`, `heldReason`, `holdText(text,
  reason)` and the signal `textHeld(text, reason)` (draft mode); `pendingText`,
  `pending`; `standingNote` (a line under the closed cell); `announced`,
  `lastAnnounced`; `whyInvalid()`, `check(text)`, `releaseFocus()`.
  `keep(byKey, leaving)` returns whether it closed: without `leaving`, text
  that is no value is refused.
- Details: leaving with text that is no value says "Not changed: “300” · u8
  takes 0 to 255." (the typed text echoed). The editor's border is `error`
  while its text is no value (`scalarEditorBorder`). A closed cell's Escape is
  no longer taken.
- `codeLabel` turns a negative code into its bits at the type's width in hex
  ("Off (0xFF)", was "-0x01").

QML, `EndpointPanel` (Details) and the Batch's item pane:
- A host calls `registerQmlTypes()` (each row's kind glyph is a `KindIcon`).
- Each row has a kind glyph (`kindIcon`) after its chevron; the name starts
  after it (`glyphX`, `nameX`); the header's "Name" stands over the root
  row's name; the step's room and the hard cap leave room for the glyph; a
  name keeps `Type.nameFloor`. The delegates take `kind` (the model's `kind`
  role, or worked out from what the row holds).
- `-` collapses everything under the row; the menu reads "Collapse all
  under\t-".
- A value's `note` role shows under its closed cell (`standingNote`).
- New shared `ErrorGlyph.qml`; the inline copies in `EndpointPanel` and
  `BatchPanel` are gone (both still have `endpointStatusGlyph` etc. by name).

C++:
- `watch_format`: `Parts parts(value, format, names)` ({word, code}); `text()`
  gives "Idle (2)", "false (0)", "true (2)" for a bool byte of 2, "Unknown
  (7)", in Hex "Idle (0x02)", "Off (0xFF)"; Original floats in their shortest
  exact text (0.1), Dec with every digit (0.100000001, 17 for f64). A number
  out of range reads "u32 takes 0 to 4294967295 (0x00000000 to 0xFFFFFFFF)."
  (was "“…” is out of range for u32. Enter a number from …").
- `value_words::takes` reads "u8 takes 0 to 255." for integers, no digit
  grouping (was "Enter a number from 0 to 255.").
- `WatchlistModel`: roles `valueWord`, `valueCode`, `heldText`, `heldReason`,
  `heldKind`, `writeState`, `writtenText`, `writtenAt`, `changedAt`;
  `shownText(row)`, `shownFor(row, text)`, `setHeld()`, `dropHeld()`,
  `dropHeldExcept(device)`, `heldText()`, `setWriteState()`,
  `forgetChanges()`. A float's `editorText` is its shortest exact text.
- `WatchRows`: forwards those roles; `access` on every node of a Field;
  `heldBelow` and `changedBelow` on folded nodes; `branchSpan(row)`; the folded
  summary uses `valueWord` (words without codes).
- `DynamicWatchlist::readQuietly()`: every row read once, not counted in the
  pace, the status left as it is; Start forgets the readings to compare with.
- `DynamicConfiguratorProvider`: `watchWriteAt`, `holdWatchText(row, text,
  reason)`, `dropWatchHeld(row)`. The write words: "Writing … = …", "Wrote
  22:31:05 · device.Config.Gain = 2 · read back 2", "… · the device reads back
  10", "… · not read back: …", "Write not confirmed … · the reply was lost; it
  may have been written · it holds 2", "Write refused … · the device does not
  take this value · it holds 3", "Not written · … is larger than one write …".
  A refused write is held in its row; after any write attempt a stopped
  Watchlist reads the list once quietly (`readQuietly()`, was a Read once with
  its pace and status): a write leaves every value stale, so one Field alone
  would leave the other rows stale. Details: an Apply the
  device refuses keeps its draft, reads the Field once, notes each edited value
  "Not applied · device holds 3" and says "Apply refused 22:29:21 · the device
  does not take these values"; Apply stays on, an edit clears its note, Cancel
  drops it all.
- `ValueModel`: `KindRole` (`kind`), `NoteRole` (`note`), `unsentTexts()`,
  `setNotes()`, `clearNote()`, `hasNotes()`.

Checks: `tests/qml_layout/WatchLook.cpp` (new: the design's checks 1-15, 19
and 21 at 100 % and 125 %, `watch-wl9-*.png`), `DetailsTree.cpp` (18, 19, the
kinds design's 10, "-"), `DeviceTreeKinds.cpp` (20), `TypedWatch.cpp`,
`WatchTree.cpp` (the kinds design's 10), `ValueCell.cpp`,
`DetailsTreeChecks.inc`, `tests/theme_contrast` (16),
`tests/dynamic_watchlist` (the forms and words), `tests/qt_connection` (the
write words, a held refusal, Details' refused Apply on the demo device).

## Device tree: one tree of groups, a kinds filter, paths that read the same everywhere (November 2026)

The designer's review of 20 November 2026 (section 14 of the named-types
plan, reconciled in section 15), part A: everything that works on today's
flat (v3.0) descriptors. Part B (nested group records, full type names
`scope::name`, the depth and path ceilings) follows the SDK's group tree.

Paths, one grammar everywhere (`PathGrammar.hpp`, new, in the base library):
- Groups and the endpoint join with "/", members with ".", elements as
  `[i]`: `device/Config.Gain`, `data/Samples[3]`,
  `metrology/harmonics/phaseA/Spectrum.Window`. Was `device.Config.Gain`.
  The "/" part is what device code reads, so Copy path pastes into it. A
  flat group or endpoint name holding "/", ".", "[", "]" or "\" escapes it
  with "\" (`power\.meter/Voltage`).
- Every path the UX writes is in this form: `EndpointModel`'s `path` role
  and `pathOf()`, `fieldPath()`, `EndpointEntry::path`, the Dynamic
  provider's `selection`, the Watchlist's row names (`WatchEntry::name`), the
  Batch's item paths, the words of the write and watch messages, the Plot's
  and the Trend's lane names, and the log lines made from them.
- Everything typed or saved is read in either form: the Watchlist's "+" row
  (`checkWatchPath`, `addWatchPaths`, `watchPathCandidates`, which now
  completes one segment at a time: `device/`, then `device/Config`), the
  Batch's lines (`checkBatchPath`, `batchPathCandidates`, `addBatchPaths`),
  and a row saved without a device. An older dotted key is read against the
  device's group names: the longest one it starts with and that a "." follows,
  then the endpoint, then the members (a group named `a.b` still resolves).
  Saved Watchlists keep their `{group, name, member}` bindings unchanged.
- `WatchlistModel`'s `leafStart` and `WatchRows::steps()` follow the grammar;
  a step before a "/" is a group (`Step::group`). `path_grammar::escaped`,
  `unescaped`, `endpoint`, `compose`, `parse`, `parseDotted`, `parseAny`,
  `canonical`, `canonicalPrefix`, `leafStart`, `lastSeparator`, `slashed`.

Model, `EndpointModel`:
- No category rows. The top rows are the groups; a flat descriptor's
  same-named catalogs of the three families are one group, the groups in the
  order the families first name them (the Fields', then the Commands', then
  the Services'). Inside a group: its subgroups, then its Fields, Commands and
  Services, each in declaration order. `GroupOutline` (new) is the outline the
  tree is built from; `outlineOf()` makes it from a flat descriptor, and part
  B's group records replace that one function.
- A group row: `kind` "group", `category` 0 (was the family's), `count`
  everything under it, new roles `fieldCount`, `commandCount`,
  `serviceCount`, `groupCount` (everything under it), `detail` "7 Fields · 1
  Command in 4 groups", `path` the group's path ("metrology/harmonics").
  `typeName` (new, `TypeNameRole`): a named type, empty until part B.
- Properties `fieldTotal`, `commandTotal`, `serviceTotal` (the device's
  totals, for the kinds filter) and `deepestGroup` (0 for a flat descriptor,
  -1 for none), signal `totalsChanged`; `groupNames()`;
  `indexOfGroupPath(path)` (new). `indexOfPath()` takes names from the root
  without a category ("device/Config/Gain", was "Fields/device/Config/Gain");
  a name may escape its own "/" as "\/".

`TreeFilter`:
- Matches by path segments: "/" and "." are one separator, the segments of
  the text match a row's path segments in order with gaps, the last in the
  row's own name (`harm/H3`); text of one segment matches the name, or a
  `typeName` as a whole. `kinds` (Fields 1, Commands 2, Services 4) narrows
  it to endpoints of those kinds, with or without text; `active`, `run(index)`
  (where the text matched: `{in: "name" | "type", start, length}`). The device
  files' views (constructed with role numbers) match as before.

QML, `EndpointTreePanel` and `EndpointTreeRow`:
- A funnel, `endpointKindsFilter` (an `IconToolButton`, new `ToolIcon`
  "filter"), one Tab stop after the find field; its menu `endpointKindsMenu`
  has checkable `KindsMenuItem`s (new) "Fields", "Commands", "Services" with
  the device's totals muted, and "Show all". `kindsShown` (bits as
  `TreeFilter.kinds`), `kindsOn`, `kindsWords`, `toggleKind(bit)`; the
  status line reads "Commands only · 3 matches".
- Group counts in words, Fields first, from the new roles (`countParts(model)`,
  `countFull(model)`; `countText(count, category)` is gone); whole parts drop
  from the right with "· …" when room is short; the tooltip and the
  accessible name carry the whole, with "in N groups". The row takes
  `countParts`, `countFull` (was `countText`).
- One indent step for the whole tree, `indentStep` (16 px while a name at
  `indentDepth`, the deepest group + 2, keeps 6 body heights, then evenly
  less, never under 8); the row's `indentStep` sets its `indentation` (the
  per-row `indentRoom` is gone). rw now gives way measured on a depth-3 row.
- A context line, `endpointTreeContext`, over the tree under its header once
  it is scrolled: the folder glyph and the group's path (`contextPath`) as a
  `PathLabel` whose segments are links (`revealGroupPath(path)`); it never
  covers the current row. A provider signal `revealGroupRequested(path)` makes
  every tree show a group.
- A new descriptor opens its groups one level when there are 7 or fewer
  (`openLimit`), else none (was: the categories and their catalogs).
  "Collapse all" leaves the top-level groups.
- Find's placeholder is "Find by name, path or type (Ctrl+F)"; the row's
  `matchRun` (was `matchText`, `matched` is now derived) marks the run in the
  name or in the Type cell. A model without a `kind` role: a row that is not
  an endpoint is a group at any depth (was "category" at the top).
- The category rule (`categoryRule`) is gone.

QML, `PathLabel` (new): the one path label for the Watchlist's List, Details'
title, the Batch's list (`batchRowPath`; `BatchPanel.pathMarkup()` is gone)
and the context line. Prefix and separators `textMuted`, the leaf
`textPrimary` (or `leafWeight`); whole segments drop under one "…" (the
middle groups nearest the branch, then the branch, then the remaining
groups, then the endpoint; the nearest parent last), and only then the leaf
elides in its middle; `spokenName` is leaf first ("H3, in metrology,
harmonics, phaseA"); the tooltip breaks after each "/"; left to right in a
mirrored layout. `interactive`: the prefix's groups are links
(`segmentActivated(groupPath)`), one Tab stop, Left and Right between them,
Enter shows one. `path`, `font`, `prefixColor`, `leafColor`, `tabStop`,
`leafLink`, `elided`, `drops`, `shown`, `usedWidth`, `prefixObjectName`,
`leafObjectName`.

QML, `WatchlistPanel`:
- The List's name is a `PathLabel` (`watchRowPath`; its texts keep the names
  `watchRowPrefix` and `watchRowLeaf`).
- The Name column's cap has a ceiling: `max(24 × bodyPixels, min(nameSeen +
  columnGap, 40 × bodyPixels))`. Only a path past it elides, by whole
  segments (amends WL-9's "the cap never elides a name").
- The tree joins a chain of single-child groups into one row
  (`metrology/harmonics/phaseA`), its box and count the last group's; a second
  child splits it (`WatchRows::joinChains`).

QML, `EndpointPanel` (Details): the title (`endpointSelectionTitle`) is a
breadcrumb, an interactive `PathLabel` with its leaf DemiBold; a group's link
calls `revealGroup(path)`, which emits `groupRevealRequested(path)` and asks
the provider's `revealGroup(path)` where it has one.

`DynamicConfiguratorProvider`: `revealGroup(path)` and the signal
`revealGroupRequested(path)`; `watchRefusal` gives none for a group with no
Fields (it has no box, as a Command has none). The definitions model behind
Details' metadata tree keeps every group row outside the selection's parent,
so the tree's root stays alive when the categories it once kept are gone.

`EndpointTreePanel`: a selection whose index dies in a model reset is no
longer revealed after the reset (`selectionStale`); revealing it scrolled to
a row of the cleared model.

`WatchRows`: folds saved under the dotted names (`a.b.Spectrum`) are read
once against the rows' new paths and kept under the "/" names, and
`foldedChanged` carries them back to the saver.

`TracePlot`: a drop from the Device tree finds the Watchlist's values under
what was dropped by their "/" paths (a group's included). The Batch's
suggestions find a Command's or Service's signature by its catalog and name
(`findCommand(group, name)`), not by the path the GUI writes.

Checks: `tests/qml_layout/DeviceTreeGroups.cpp` (new: the path grammar, groups
inside groups over a model shaped as a group tree, counts with their groups,
the indent step, the context line, find by path and type, the kinds filter,
the path label alone, the opening rule; `device-tree-groups-*.png`),
`DeviceTreeKinds.cpp` (the one tree on the demo device, the merged folder,
the kinds filter with the device's totals, the context line, find by
segments; `device-tree-context-*.png`, `device-tree-kinds-funnel-*.png`),
`WatchLook.cpp` (22: the path label, the ceiling, joined chains;
`watch-list-long-path-*.png`, `watch-tree-chains-560.png`),
`DetailsLayout.cpp` (the breadcrumb; `details-breadcrumb-*.png`),
`TreeActions.cpp`, and the provider suites' paths.

## The SDK's descriptor v3.1 read as it is (November 2026)

The SDK pinned by CI moves to `telemetry-sdk` main `3cd9ce8` (descriptor v3.1:
type names on by default, the compact attribute area, the group tree). A
device built from it names its enums and structs, so its descriptor's header
says minor 1; a group tree also sets header flag bit 0.

`DescriptorContent::check()`, the Descriptor view's own reading of the
header before the SDK parses the rest, refused every minor other than 0 and
every header flag, so a v3.1 device's `descriptor.bin` read "its bytes are not
laid out as a descriptor (at byte 6)". It now takes minor 0 or 1 and, with
minor 1, the group tree's flag; a minor past 1 and any other flag are still
refused at bytes 6 and 10. Everything after the header is the SDK's, as before.

The generated-QML checks need the generator of the same SDK: a generator older
than v3.1 refuses a v3.1 header ("telemetry_codegen: header version/flags").
Build the core wheel from the SDK checkout the suites build against, as CI's
generated-QML job does; nothing in this repository pins it.

Checks: `tests/device_files` (the descriptor of its device reads with minor 1;
minor 2 and flag 2 are refused at their bytes).

## Device tree: nested groups, named types, drag and drop at any depth (November 2026)

Part B of the designer's review of 20 November 2026 (section 14, reconciled in
15) and its section 16, on the SDK's descriptor v3.1 (`3cd9ce8`).

**Nested groups.** `outlineOf()` reads a group tree's group records: every
family lists the same groups in pre-order, each naming its parent, and the tree
shows them at any depth, subgroups first. A flat descriptor reads as before.
`EndpointEntry::group` is the group's key: a flat catalog's name, a tree's
groups joined by "/" (`power/metrology/harmonics/phaseA`).

**Named types.** `schema_text::typeText` writes a named enum or struct by its
name, `adc::Config`, `adc::Config[4]`; an unnamed one as before, `struct (3)`.
A signature names its named structs, `(adc::Reference) -> adc::Offset`; an
unnamed one keeps its members, `(f32, f32) -> (f32)`. New:
`schema_text::typeName`, `typeWords` ("struct adc::Config · 3 members"),
`typeSpoken` ("struct Config in adc, 3 members"), `shortScopes`
("…::Config") and `groupPath`. `EndpointModel` fills `TypeNameRole` (a Field's
named type, its array element's, or a signature that names one), gains
`TypeSpokenRole` and `widestShortFieldType`, and a Field's detail says
"Field · struct adc::Config · 3 members · …". Find by type counts named types
only: a signature's `f32` is no name.

QML, `TypeLabel` (new): one two-tone type label, the scope and "::" muted, the
own name brighter; `shortScopes` cuts every scope to "…::"; a find's run is
underlined and shows the scope. The Device tree's Type cell, the Watchlist's
and Details' tables use it. Its `text` is styled text: read `typeText` (the
model's) or `shown` (what it shows). Each of the three columns gives its scopes
way as a whole: the Device tree after rw and before the indent step
(`typeScopesCut`, measured on a depth-3 row), the Watchlist after rw and Status
(`typeScopesCut`; `fillValueX` and `deepestRoom` take the type column's width
as a third argument), Details before its Type column hides
(`typeScopesCut(width)`; `typeWidth(width)` takes the width). Each header's
tooltip says "Scopes are hidden for room; hover a type for its full name.", and
a type's tooltip holds the whole name.

**The Watchlist on a group tree.** Saved bindings keep `{group, name, member}`;
`group` is the group's key, so a tree's `{group: "power/metrology", ...}` and an
older project's flat `{group: "device", ...}` both reopen, and a group a device
lacks is kept as a row whose path is written as that device writes paths.
`DynamicWatchlist::pathOf(group, name, member)` writes it; `valuePaths(path)`
lists every value a path names. Completion offers one group segment per Tab at
any depth (`demo/` offers `demo/adc/`).

**The ceilings.** A host reads groups 255 levels deep and names and paths of
4,096 bytes (`ParseLimits`), more than the SDK builds by default (8 levels, 64
and 256 bytes). Past the SDK's default depth the Device tree's indent step may
go down to a quarter of the full one (`producerDepth`). The Descriptor view
says a descriptor past a host ceiling in words (`Problem::Limit`).

**The Descriptor view.** A tree's groups nest under each family (a family shows
only the groups that hold something of it); the JSON copy adds `typeName`, the
TSV copy a `typeName` column.

**The web Configurator.** `Provider.js` copies a type's `name`, writes a named
enum or struct by it (`type`, and `typeName` on a row) and shows a tree's group
by its path.

**Drag and drop (section 16).** A Device tree drag carries what was picked,
`{from: "device", items: [{kind, path}], paths}`, never its expansion; kind is
"group", "field", "member", "element", "command" or "service". The tree picks
rows with Ctrl+click, Shift+click, Shift+Up/Down and Ctrl+Space (`pickClick`,
`pickedCount`, `dropItems`). A plain click picks nothing: it lets every pick go
and remembers the row, which shows as the provider's selection (a provider may
still refuse it); Ctrl+click then picks that row with the clicked one, and
Shift+click the rows between. A drag acts on the picked rows when the pressed row
is one of them, in tree order. A badge (`DragBadge`, new) made at the press
rides on the cursor. `DynamicConfiguratorProvider::dropPlan(items, target)` and
`dropOn(items, target)` expand a drop at any depth for "watchlist", "plot" or
"batch": a group is recursive; Commands and Services enter the Batch only when
picked by themselves; all or nothing; one Undo per drop (a Plot drop's
Watchlist rows and curves merge into one step through
`WatchTraces::plotMany(paths, mergeKey)`). The Watchlist, the Plot and the
Batch say the plan's words on their frame while dragged over, and a refusal in
the error colour with the error glyph; the Batch draws its insertion line.
Space, Ctrl+P and Ctrl+B in the Device tree, and its row menu's counted drops,
do what the drops do; the Watchlist's row menu and Ctrl+B add its rows to the
Batch. `dragPaths(index)` stays for hosts and walks any depth.

Checks: `tests/qml_layout/DeviceTreeNamed.cpp` (new: nested groups, named
types, the scopes' give-way, find by either form, the ceilings, `attrs.hex`
against `named.hex`, the Descriptor view's tree and export, picking, keys, the
row menu, the badge; `device-tree-nested-280/420.png`,
`device-tree-scoped-types-420.png`), `tests/qt_connection/Drops.cpp` (new: the
real provider on a group tree: saved bindings, completion, every drop and its
Undo, the frames under a real drag's events; `drag-badge-over-watchlist.png`,
`plot-refusal.png`), `tests/web_type_names` (new: the web Configurator in
headless Chromium), `WatchLook.cpp` (the Watchlist's scopes;
`watch-scoped-types-320.png`); the provider suites' type texts.
`DeviceTreeKinds.cpp` builds its device without names, so the unnamed words
stay covered.

## The Watchlist: a refused value can be edited again (WL-9b, November 2026)

After a refused write the row took no new value by a double-click. The value's
double-click handler lived in the value box, which hides whenever the
`ValueCell` lies over it - a held text, a write under way, a confirmed write's
flash - so the double-click reached nothing; F2 and Enter still opened it.

`WatchlistPanel`: the double-click is on its own area under the cell
(`watchValueTapArea`), present on every value row and reaching as far left as
the cell shows, a long held text included. A double-click, F2 or Enter opens
a held text as it was typed, selected; Esc in the editor keeps it held, Esc on
the row drops it, as before. The held text's tooltip ends "F2 to change it ·
Esc drops it".

`ValueCell` (draft mode):
- Opened on a held text (`openedHeld`), any value left in it is written by
  `commitText`, the value the device holds too: only a write lets go of a held
  text, and before this nothing was written when the text typed was the
  device's own, so the held text stayed.
- `heldHint`: words at the end of the held text's tooltip, the owner's keys
  ("" by default). The tooltip (`valueHeldToolTip`) is on the glyph and the
  text, with the whole text first when it is cut, after 700 ms.
- `editorWidth` includes a held text that reaches left of the cell.

Details' cells (live mode) and their refused draft are unchanged.

Checks: `tests/qml_layout/WatchLook.cpp` (WL-9b: in the Tree and the List a
refused write, then a double-click on the struck text, F2 and Enter each open
it selected and Esc keeps it, the tooltip, Esc on the row, a valid value and
the device's own value written and the held text gone, a double-click on a
long held text left of the Value column), `DetailsTree.cpp` (a refused
Apply's draft cell opens on its draft and Esc keeps it).

## Paths take the room they have; completion writes the new grammar (PL-1, WL-10a, November 2026)

**PathLabel measures once.** Every piece is placed at the advance width its
font gives it, the same number that decides which segments drop, and a piece
within 1 px of its room fits (`tolerance`). The leaf's room used to be the
label's width less the prefix Text's own width, which counts a glyph's overhang
past its advance ("/" in Segoe UI: 0.09 px at 100 %); a label sized to its
implicit width, the ceiling of the advances, then cut its leaf whenever their
fractions summed below one pixel: the owner's "measure/P…r" beside a whole
"measure/Current". New, read-only: `shortestWidth` (the label with every
segment that can drop gone, its leaf whole), `leafX`, `leafFits`, and the
functions `measure(shape)` and `prefixAdvance(shape)`. A host gives the label
the room it has, not `Math.min(implicitWidth, room)`. An interactive label
narrowed until its last link drops stays a Tab stop while it holds the keys.

**The Batch's Item cell gives way in the design's order (§5).** The path label
takes the cell; the arguments elide first, down to `Type.nameFloor`; then the
path drops whole segments beside them; when even "…/leaf" would not fit beside
that floor the arguments hide (whole in the row's tooltip and in the pane) and
the path takes the cell back; last, the leaf elides in its middle. The row's …
and × already kept their place (2 × `rowHeight`) and still do; measured, the
cell is as wide with the pointer on the row as off it. Arguments used to take
up to half the cell before any segment dropped, which is how "…/SetEnabled
enabled=false" lost its group beside "control/Scale value=0 facto…".

**PathAddRow steps into a container only as the candidate says.** `into()`
appends a candidate's `next` ("." for a struct, "[" for an array) and nothing
else: there is no "." by default any more. A group's path ends in its "/" and
declares none, so picking one writes "measure/" and lists what it holds, where
it wrote "measure/.". An adapter whose container candidates relied on the
default sets `next: "."`. A group row shows its `typeText` when it has one
(the Batch's "1 Command, 1 Service"), else its Fields.

**The Batch's "+" in the Watchlist's grammar.**
`DynamicConfiguratorProvider::batchPathCandidates` lists, before its headings,
the groups the text goes on to, one level at a time, `{path: "demo/adc/",
completion, kindCode: "group", typeText, values, container: true}`, each
holding something of the kind asked, and inside a Field its members and
elements, `{path, completion, kindCode: "member", typeText, operation,
container, next}`, each adding a read of the whole Field. A typed group name
("dev") now highlights its group: Enter goes into "device/" (`checkBatchPath`
says "Enter goes into device/.") where it added the first Field. Picking a
struct's or an array's Field in the Batch still gives its path, the Batch's
item; "." or "[" typed after it lists the members or elements. The rows'
examples are written in the new grammar: "device/Config.Gain,
data/Samples[3]" and "control/Scale".

Checks: `tests/qml_layout/PathLabelChecks.hpp` (new: the one rule for every
path label) in `DetailsLayout.cpp` (the Batch's rows from 300 to 1,200 px and
back, side by side and stacked, hovered and not, with the cell's order;
Details' title; `batch-paths-760-hover.png`, `batch-paths-1200-hover.png`),
`WatchLook.cpp` (the Watchlist's List) and `DeviceTreeGroups.cpp` (the context
line, and labels at exactly their implicit width, which failed before);
`tests/qml_layout/PathCompletion.cpp` (new: both "+" rows over the real
provider and a TCP connection, a group, a subgroup, an endpoint, a member and
an element; `path-completion-*.png`); `tests/qt_connection/main.cpp` (the
Batch's group and member rows).

## The Log says what happened, to what (LG-1, November 2026)

**A line names its target and its outcome.** `LogModel::record(QVariantMap)`
takes an event with `source`, `kind` (the `KindIcon` glyph), `path` in the one
grammar, `values` (what follows the path: `= 2`, `(true)`, `(2, 3) → 6`),
`text` (the outcome's words) and either `severity` or `result`. `result` is
the outcome's kind and alone decides the severity: `ok` and `pending` Info,
`doubt` a Warning, `refused` and `failed` an Error. A host never picks a
severity from the words any more; the client's regular expression over
"fail|refus|…" is gone. `append(severity, source, text)` still logs a plain
event. New roles: `kind`, `path`, `values`, `detail`, `line`; `text` stays the
words, so a plain event reads as before, and `newest()`, `appended` and Copy
use the line (path, values and words).

**One line per operation.** Events under one `key` share a line. A `pending`
event waits `LogModel::progressThresholdMs` (1 s) and shows only if the
operation is still running; its outcome then replaces that line, keeping its
time, and an outcome before the threshold is the only line. A later event
under the key (what a refused Field holds) replaces the line too. So "Command
pending" followed by "Executed" is now one line, "control/Reset  executed".

**The provider tells the Log.** `DynamicConfiguratorProvider::operationOutcome`
is emitted for Details' Apply, Execute and Call and for a Watchlist row's
write: `pending` at the start, then the outcome under the same key. Pass it
on as it is: `onOperationOutcome: function(outcome) { eventLog.record(outcome) }`.
Words: Details' verb in the past and " · " a detail - `written · read back
2`, `written · the device reads back 3` (a doubt), `written · not read back:
…`, `executed`, `accepted · not confirmed finished` (a doubt), `called · 19
ms`, `refused · <why>`, `not confirmed · the reply was lost, …` (a doubt),
`failed · <why>`; past the threshold the time taken (" · 2.6 s"). One value
in an Apply names its place in the Field (`device/Config.Gain = 2`); several
name the Field and count them (`written · 3 values · read back`); a refused
value's line gains " · it holds 3" from the read after it. Reads are not
logged. `writeOutcome`, `commandOutcome` and `serviceOutcome` are unchanged
for status lines; a host that logged them should switch to the signal.
`ValueModel::callLine(texts, bare)` gives the "(2, 3)" form.

**Grouped problems.** `ProblemsModel::raise()` takes `items` after `scope`: one
summary line ("8 watched values wait for a device") in Problems and in the
Log, the list in the `detail` role (20 lines, then "and 12 more"; Copy writes
them all). Raised again, the summary and list change in place. A host that
joined many lines into one problem's text should give a summary and items
instead. `resolveWith(key, words, severity, items)` resolves with a line
saying what changed ("All 8 watched values found on Emulated device"; a
warning with what is left, "5 of 8 found on Emulated device · 3 are not on
it"). `resolve(key)` without words logs "Resolved: " and the summary's first
line only, never a line of the list.

**LogLine.qml** draws one line for a host's list - time, a glyph for a warning
or an error only, the source, the kind glyph, a `PathLabel`, the values and
the words - with `expanded` for the current row (the words whole, a list
open) and `narrow` below 360 px (no source column; the word stays in
`spoken`, the row's accessible name). An info line has no glyph and its words
are `textSecondary`; a warning's and an error's are `textPrimary`.

Checks: `tests/device_files/event_log.cpp` (the pending threshold, one line
per operation, severity from the kind, grouped problems and their
resolution), `tests/dynamic_qml_configurator/main.cpp` ("outcomes": every
operation's outcome from the real provider, into a LogModel),
`tests/qml_layout/LogLines.cpp` (new: the lines as drawn - a Command, a
refused write, a Service, a grouped warning opened and its resolution, the
give-way at 320 px; `log-lines-*.png`).

## Everything old out: the static GUI, flat fixtures, v3.0 and the old path grammar (R4, November 2026)

The owner's decisions of 21 and 26 November 2026: one way to describe and to
address a device, and descriptor v3.1 only. No project uses the library yet,
so nothing is migrated or converted; a host that used any of the following
changes as each part says. The pinned SDK is `telemetry-sdk` main `489ae5e`
(the group tree is the only public Model, `makeId` is internal, decoders
refuse v3.0).

**The Static GUI is gone; the GUI is Dynamic only.** Removed:
`StaticConfiguratorProvider`, `StaticConfiguratorBinding.hpp`,
`StaticConfigurator.md`, the CMake target and package component
`TelemetryUX::static_configurator`; the `telemetry-ux-codegen` Python package
(`python/telemetry_ux_codegen`, `setup.py`, `pyproject.toml`, `MANIFEST.in`),
which supplied the SDK generator's `--targets qml` and `--ux-starter web|qml`;
`examples/codegen_qml`, `tests/codegen_qml`, `tests/static_qml_configurator`
and `tests/web_starter`. In the browser: `createStaticProvider`, its adapter and
the Static branch of `createSessionProvider` (a Session whose `mode` is not
`dynamic` is refused with a `TypeError`), the demos' Static/Dynamic choice, the
own-device starter's `--codegen-python`, `starter-options.js` and
`static-context.js`, and the demo server's `/schema-header.bin`. The SDK's
Static C++, JavaScript and TypeScript clients and its generator stay; they serve
host code, not the GUI.

- A Qt host that built `StaticConfiguratorProvider{device_api::qml::configuratorBinding(api)}`
  admits the device's Descriptor with an SDK Workbench and gives the view a
  `DynamicConfiguratorProvider` over a `DynamicConfiguratorBinding`, or over
  `QtConnectionBinding` for an SDK Qt Session ([Dynamic provider](doc/DynamicConfigurator.md)).
  `find_package(TelemetryUX COMPONENTS static_configurator)` no longer finds
  anything; ask for `dynamic_configurator` or `qt_connection`.
- A browser host that imported the generated `ui/DevicePage.js` (`mountDevice`)
  or called `createStaticProvider({client, metadata, sdk})` connects with
  `connectDynamic({transport})` and mounts `mountConfigurator(host, {session})`,
  or keeps its admitted `DynamicClient` and calls `createDynamicProvider({client})`.
  `PresentationState.mode` is always `'dynamic'`; the view's mode badge says
  "Dynamic Descriptor".
- CI: the jobs "Installed codegen (ubuntu-24.04)" and "Installed codegen
  (windows-2022)" are gone, and "Installed generated QML example (Linux)" is
  now "Installed Dynamic QML Configurator (Linux)". The web jobs build no
  generator wheels; the browser suites run the Dynamic journey only, with their
  assertion floors lowered to what that journey proves.

**Fixtures and examples are group trees.** Every flat `Model{fields, commands,
services}`, catalog table and `group(name, table)` in this repository became
`Model{group(name, items...)...}`: `examples/inspector/DemoPeer.cpp`,
`examples/dynamic_qml/Device.hpp`, `examples/structured_client/Device.hpp`,
`examples/web_demo/native/Model.hpp`, `examples/web_device_starter/native/Device.hpp`,
`tests/device_files` (`main.cpp`, `event_log.cpp`, `panel.cpp`),
`tests/dynamic_qml_configurator/Fixture.hpp`, `tests/dynamic_watchlist/main.cpp`,
`tests/endpoint_previews` (`main.cpp`, `model.cpp`),
`tests/inspector_qml/WatchlistFailures.cpp` and `tests/qml_layout`
(`DetailsLayout.cpp`, `DeviceTreeKinds.cpp`). A group's number is now its place
in the one tree, shared by the three kinds, so a Command or a Service in a group
after the Fields' groups has a new ID: in the Inspector's demo `control/Calibrate`
is group 3, and the writable peer's Services moved into a group of their own,
`service`, because a tree's names are unique in a group and `Ping` and `Empty`
name a Command too. A peer that binds its own device makes its groups from a
function of that device (`writableDevice(owner)`), so the prototype and every
peer share one Model type. The web demo's default Descriptor changed with the
tree; `tests/watchlist_scaling` holds its new hash.

**Descriptor v3.1 only.** `DescriptorContent::check()` refuses a header with
minor 0 as `Problem::OldMinor` at byte 6, in the SDK's words: "Descriptor v3.0
is not supported: this SDK reads descriptor v3.1 only"
(`telemetry::runtime::versionRefusal`); any header flag but the group tree's is
refused at byte 10. No fixture, golden or check here holds v3.0 bytes.

**One path grammar, no older keys.** Paths are `group/.../endpoint`, then
`.member` and `[i]`. Removed from `PathGrammar.hpp`: `parseDotted`, `parseAny`,
`canonical`, `canonicalPrefix`, `compose` and `groupName`. The Watchlist
(`resolvePath`, `valuePaths`, `binding`, `pathCandidates`), the Batch's finder
and the "+" completion read the one grammar only: `device.Config.Gain` is not a
path ("Write a path such as device/Config.Gain or data/Samples[3].") and a
dotted start completes to nothing. `WatchRows` no longer rewrites folds saved
in the dotted form (`migrateFolds` is gone) and no longer splits a
`Catalog / Name` label; the Device tree's fallback path for a model without
`pathOf` joins names with `/`. A project or Watchlist state saved with dotted
keys is not translated: rewrite its keys by hand, `device.Config.Gain` as
`device/Config.Gain`, a nested group as `power/meter/Voltage`.

Kept on purpose: the `\` escapes of a name that holds a path character. A
group tree's names never do, but the SDK still decodes a flat v3.1 descriptor
(header flags 0), whose names may, and writes such a path escaped
(`power\.meter/Voltage`); the UX reads it the same way.

Checks: every UX suite against SDK `489ae5e`; `tests/dynamic_watchlist`
(`nestedGroups`: the one grammar over nested groups, dotted keys refused),
`tests/qml_layout/DeviceTreeGroups.cpp` (dotted keys parse as nothing),
`tests/dynamic_watchlist/watch_rows.cpp` (steps of the one grammar only),
`tests/device_files` (a v3.0 header refused in the SDK's words),
`tests/presentation_metadata` (hints drawn by the Dynamic provider in QML) and
`tests/web_element/SSR.mjs` (no `createStaticProvider` export).

## Details keeps its rows on a second Read; the Plot keys a dropped group by its full path (DT-2, November 2026)

**What was wrong.** A Read of the Field Details already showed reset the
values model (`ValueModel::resetSnapshot`). A reset makes a `TreeView` rebuild
with every row's delegate released as not reusable, and Qt Quick deletes such a
delegate a turn later (`deleteLater`), leaving it in the scene until then. A
frame drawn in that turn showed the old rows beside the new root: "Config,
Config, Gain, Enabled, SamplePeriodMs" for one frame, in about one second Read
of three on the client. At the table's own layout right after the reset the old
rows were there every time (39 of 39 second Reads on the client's check).

**What changed.**
- `ValueModel::refreshSnapshot(const WorkbenchView&)`: the same Field read
  again takes the view's newer snapshot in place. Every loaded row is found
  again (its node, its value, its typed text) and announced with
  `dataChanged`; nothing is reset, so the table keeps its rows, folds, current
  row and delegates. It returns false, and changes nothing, when the rows are
  not that view's Field values outside a draft, or when a loaded row's place
  now holds another kind of value, name or number of children; the caller then
  resets as before. It compares with what `noteUpdate()` kept, as a reset does:
  the rows first stop saying they changed, the new signal
  `ValueModel::refreshing()` is emitted, then the changed rows say so
  (`UpdatedRole`), so each changed cell flashes once.
- `DynamicConfiguratorProvider` calls it for a finished Read (not a Read that
  restores a refused draft, not after an Apply) and resets otherwise.
- `EndpointPanel` takes `refreshing()` as it takes a reset for the cells'
  flash; the status line's flash is decided a turn after the action ends,
  when the line's text has caught up (it did only because a reset made it
  read again).
- Every other reset still rebuilds the table; the rows a reset leaves to be
  deleted are hidden at `modelAboutToBeReset`, as a table hides a row it keeps
  for reuse, so no frame draws them beside the new ones.
- `DynamicConfiguratorProvider::watchPaths()`: every Watchlist row's path in row
  order, as the Watchlist names it and the live Plot keys it. `TracePlot` takes
  the values under a dropped path from it. It made them again from a row's
  group and name, and escaped a nested group's own "/" as a name's
  (`demo\/adc/Config.RateHz` for `demo/adc/Config.RateHz`), so a nested
  group's values never matched.

Checks: `tests/dynamic_qml_configurator` (`fieldReadFromDefinition` reads the
Field 30 times and watches every frame and every layout of the table: no row
twice, no reset on a second Read; the Field read journey's second Read asserts
no reset and still flashes the changed cell once).

## One add-by-path for the Watchlist, the Batch and the Plot; a group brings everything (WL-10b, DD-2, December 2026)

The designer's spec of 30 November 2026, part A, with the owner's decisions
of the same day.

**What hosts see.**
- `PathCompletion` (new, `QML_ELEMENT`, `Telemetry/UX/PathCompletion.hpp`): one
  completion model for every "+" row. A provider implements
  `PathCompletionSource` (`DynamicConfiguratorProvider` does, through
  `Q_INTERFACES`): its endpoints in tree order, the values inside a Field, each
  row's note and what Enter would do with a text. `PathAddRow` draws it;
  `WatchAddRow`, `BatchAddRow` and the new `PlotAddChip` are adapters (rest
  text, target, add, words). The switches `quietStatuses`, `addStatuses`,
  `typingStatuses`, `hideWhileTyping`, `openOnEmpty`, `enterAdds` and
  `highlightBest` are gone: one behaviour. The adapter contract is now
  `add(lines)`, `reveal(check)` and `ctrlEnter(check)`; `candidates(text)`,
  `check(text)` and `enter(text)` are gone, and so are the Batch's kind
  headings.
- Removed: `DynamicConfiguratorProvider::watchPathCandidates` and
  `batchPathCandidates`. A host that listed candidates itself uses a
  `PathCompletion` with the provider as its source. `WatchlistPanel` offers
  its "+" row wherever the provider has `addWatchPaths`.
- `checkWatchPath` and `checkBatchPath` keep their keys (`message` is also
  `words`) and say "Enter adds …" with counts by kind. A group named whole
  ("power" or "power/") is an answer of its own: the Watchlist adds every value
  under it, the Batch every Field, Command and Service. `addWatchPaths` and
  `addBatchPaths` take a group as a line. The Batch's "partial" status is gone
  (the row highlights the best match instead) and a name is no longer matched
  word by word ("dev set"): the row finds as the Device tree does.
- Values in the Batch's add row: `control/Scale value=2 factor=3` sets the
  request (missing ones stay at zero; a wrong name is refused, "control/Scale
  takes value and factor, not gain."); `path = value` writes a Field, or the
  Field with one of its own members set. `endpoint_paths::Pick` gains `value`
  and `hasValue`; a Command's tail is no longer refused.
- New on the provider: `checkPlotPath(text)` and `plotPaths(lines)` (the
  Plot's "+ Value": its values join the Watchlist and the Plot in one step, as
  a drop does), `removeBatchItems(uids, words)` (one step), `batchLines()` (the
  copy form; a struct's or array's members inside a request are not carried
  and start at zero when pasted), `batchKinds`, `deviceName` (a host's name
  for the device in the words; empty says "this device").
  `DynamicBatch::removeMany`, `DynamicBatch::lineOf(..., scalarsOnly)`,
  `WatchTraces::nextColorIndex()`, `TreeFilter::findSegments` and `findIn`
  (the tree's find rule, shared).
- DD-2: a group dropped, added, pasted or sent with Ctrl+B brings every
  Field, Command and Service under it into the Batch, all enabled, in tree
  order, as one step. `dropPlan(…, "batch")` gains `kinds` {reads, writes,
  commands, services}, `leftOut` and `allow`; `dropOn` gains `calls` (the uids
  of the Commands and Services it added). With changes off the reads come and
  what acts is left out, said with "Allow changes". The Batch's rows show a
  glyph and Details' verb (Read, Write, Execute, Call); until a run the status
  line names what acts ("Not executed yet · 5 items · runs 1 Command · calls 1
  Service") and Execute's tooltip repeats it (`BatchPanel.executeTip`). The
  notice offers Undo and "Keep only the reads". Ctrl+C copies the current item
  in the add row's own form, Ctrl+Shift+C every item. The drag badge counts a
  group by kind, the parts that act in the primary text with their glyph
  (`DragBadge.make(kind, path, detail, counts)`).
- Three faults: a refused drop now says why on the target's notice line after
  the release (Watchlist, Batch, Plot); the Batch no longer adds when its field
  loses focus; suggestions use `PathLabel`, dropping whole segments.
- `TcpDemoServer::setBatchFingerprint` admits a Batch for a check (session.bin
  and batch.bin in its file table); the demo dispatches no Batch.

Left for part B (DD-1, BA-5): the landing slot and motion, transfers past one
request, the 1,024-item ceiling; the Batch header still says "of 32 items".

Checks: `tests/qml_layout/PathCompletion.cpp` (199 checks, every behaviour
above through a real provider and connection with a Batch), `BatchAdd.cpp`
and `WatchTree.cpp` (the panels with fixture providers that are no completion
source), `tests/qt_connection` (`watchPaths`, `batchPaths`, `Drops.cpp`).

## Every status in plain words from one table; a developer view names the protocol's term (S4-F, December 2026)

C++, new:
- `status_words` (`StatusWords.hpp`, dynamic configurator): `why()`, `term()`
  and `said()` for a client status, for the device's refusal (dispatch, then
  the endpoint's code read for the operation) and for a whole outcome. `why()`
  is a plain clause ("the device did not answer in time"), `term()` the
  protocol's name ("client Timeout (7)", "dispatch NotFound (4)",
  "FieldWrite ReadOnly (2)", an unnamed code as "dispatch 12"), `said()` the
  clause with the term in brackets while the developer view is on. Success
  (and a Command's Accepted) has neither.
- `file_status_words` (`FileStatusWords.hpp`, Qt connection): the same for a
  device file service's `resource::Status` ("resource InvalidFile (1)").
- `Wording` (`Wording.hpp`, a QML singleton in `Telemetry.UX`): the developer
  view's one switch for the process, `protocolTerms`, off by default; from C++
  `Wording::showTerms()` / `termsShown()` / `withTerm()`. It applies to texts
  made after it changes.

Texts that changed:
- Details, the Log, the Batch's status line, the file list, file transfers and
  a live file take their clauses from the table. Details' "no reply in time"
  is now "the device did not answer in time"; the connection's own queue is
  "the connection was busy", an endpoint's Busy "the device was busy"; a
  refusal the table has no name for is "the device refused it", never a number.
- The Batch's status line for a failure it gives no advice for: "The Batch
  failed: <why>." instead of "The Batch failed (status N).".
- A Watchlist row without a value: status "Refused: <why>" when the device
  answered no, "Failed: <why>" when no usable answer came, instead of "Field
  refused (dispatch D, endpoint E)". `WatchlistPanel` shows "Refused" or
  "Failed" in the cell and the whole status in its tooltip.
- A file write the device refused: the table's clause ("the device refused the
  content" for InvalidData) instead of "the device refused it (code N)".
- Kept: the Batch's advice for a lost reply, a busy device and a timeout, the
  transfer states that are not protocol statuses, and the technical strings
  hosts and checks read (`provider.status`, a Batch row's status key).

Checks: `tests/dynamic_qml_configurator` (`--case words`: every client status
and every endpoint code of every operation in plain words with a distinct
term, the developer view from C++ and through the QML singleton, a real
Service refusal in the Log with its term), `tests/device_files` (every file
service status), `tests/qt_connection` (a refused Watchlist row).

## A Watchlist reading is timed by its reply's arrival (PL-2 b, December 2026)

- Needs SDK 7894a02 or later (`ConnectionStorage::deliveringArrivalNs`; the
  TCP link reads on a thread of its own). CI and the release pair pin it.
- `WatchlistCompletion::completed` (a frame's time, which the Plot and the
  recording place readings at) is now when the reply's last byte arrived, as
  the SDK holds it while it hands the reply over - not when the GUI thread
  ran the callback. With no arrival (a timeout, a refusal before sending) it
  is the time now, as before. UTC goes back by the same amount.
- Measured with the client's `measure_stamps.py` (16 waves at 10 ms, the
  Plot on the GUI thread in the offscreen renderer): a reply stamped late by
  at most 13.7-15.3 ms before, 0.86-0.88 ms after; none over 5 ms after.

## The ID's descriptor, Copy as request and an ID column (NT-1, December 2026)

- `EndpointModel`: `fingerprint` (property, the descriptor the IDs are for),
  `requestHex(index)` (the endpoint's Encoded v1 request in hex: a Field read
  - a write-only one written - a Command or Service called, values zero,
  session and request number 1) and `ColumnIdRole` (`columnId`: an
  endpoint's "1:0", a group's number).
- `EndpointTreePanel`: `idColumnShown` (default false) shows the ID column at
  the right edge; the column headers' menu and the row menu switch it. The
  row menu gains Copy as request. Copy ID now copies "1:0 0x00010000
  descriptor <fingerprint>" when the descriptor is known.
- `EndpointPanel`: line 2's tooltip shows, besides line 2, "The ID is for
  descriptor <fingerprint>; it changes when the device's model changes."
## More Plots on one Watchlist's readings (LP-2 part A, December 2026)

- `WatchTraces::newPlot(parent)` makes another Plot on the same readings: its
  own curves, colours, looks, points, stacking, history and capture/restore;
  the rings, paths, pauses and recordings shared. Owned by `parent` (C++
  ownership). Readings or `clear()` given to any Plot reach all, and every
  one hears `appended()`. The 16-curve limit is per Plot.
- `plottedAnywhere(path)`: on this Plot or another on the same readings. The
  memory cap keeps a value plotted anywhere to the last.
- `TracePlot` and `TraceView` are unchanged: give a `TracePlot` the new
  object as its `traces`.

## A recording's gaps between runs (TR-4 part 1, December 2026)

- `WatchTraces::PauseReason::NotRecorded` and `setRecordedPauses(pauses)`: a
  recording shown run after run gives the time between two runs as pauses,
  in place of the live ones.
- `TraceView` draws them as bands captioned "No recording 20:36–22:14" (the
  seconds too when both ends fall in one minute); `gapWordsAt(x)` gives the
  words of any band drawn at x.

## The values between two typed numbers (S3-E, December 2026)

- `TraceView::setValueRange(low, high, path)`: the shared value axis by hand to
  exact numbers; stacked, the lane of `path`, or every number lane when `path`
  is empty. One step for Back; an empty string, or why not in words.
- `TracePlot`: Value range… in the graph menu (Range of every lane… when
  stacked) and Value range… or Lane range… in a number's chip menu open a small
  form, From and To, prefilled with what is shown; Enter applies, Esc leaves it,
  a refusal is said under the fields. Auto (A) fits the values again.

## Min, Max, Mean and Age in the Watchlist (S4-H part A, December 2026)

- `WatchRows.columns`: the optional columns shown after Value, in their own
  order - `"minimum"`, `"maximum"`, `"mean"`, `"age"`; any other name is left
  out. How the Watchlist is shown, as `tree` and `sorted` are: a host keeps it
  with its view.
- `WatchTraces::recent(path)`: over the readings of a path kept (the last ten
  minutes) that carry a number, `{count, minimum, maximum, mean, lastUtcMs}`;
  `{count: 0}` with no number kept, empty for a path never read.
- `WatchlistPanel`: ⋯ > Columns turns each on and off (Columns (no room) while
  they give way). Min, Max and Mean are right-aligned in the value's face, six
  significant digits; Age is the time since the last reading that carried a
  number, read again twice a second. A bool or an enum shows its age only; a
  value whose readings carry no number (an integer past 2^53 either way, a
  text) shows none of them. They give way first, all together, before rw.

## A value's limits in the Watchlist (S4-H part C, December 2026)

- `DynamicConfiguratorProvider.watchLimits`: by path, `{low, high}`, a bound
  not set absent; kept for paths not watched now too, as row formats are.
- `setWatchLimits(rows, low, high)`: low and high a number or null; both null
  clears them. One step of the new kind `"watch.limits"` (declared in
  `UndoHistory`), each Apply its own. `{status: ok, unchanged or refused,
  message, serial}`; refused in words: "Low must be below High.", "Type a
  number for Low or High, or leave it empty.".
- `restoreWatchLimits(map)`: a project's limits back, no step; false, and
  nothing changed, for a map that is not limits.
- `WatchlistPanel`: a row's menu has Limits…, a small form with Low and High
  (either may stay empty), Clear, Cancel and Apply. A reading outside its
  limits shows its value in the warning colour and "Above 50" or "Below 0" in
  Status.

## The Watchlist copied as a table (S3-D, December 2026)

- `WatchRows::allSourceRows()`: every source row in the order shown, those
  under a folded node too; `cells(sources)`: what a table takes of them,
  `{path, value, type, access, status, sampleValue}`.
- `WatchlistPanel`: Copy as table (Ctrl+Shift+C, and in a row's menu) puts the
  row's values, or the selection's, on the clipboard tab-separated: a title
  line, then Name, Value, Type, rw, Status, the optional columns chosen and,
  when any value has limits, Low and High. Copy the Watchlist as a table in
  the panel's menu takes every value. A tab or a line break inside a text
  becomes a space.

## A parameter set from the Watchlist (S6-A and S6-B, December 2026)

- `WatchlistModel::writableText(row)`: the row's last reading as a write
  takes it, in no number format; "" when nothing was read.
- `DynamicConfiguratorProvider`: `saveWatchSet(file, rows)` writes the values
  of rows (every row when none is given) that can be written and have been
  read as `path = value` lines under `#` lines naming the device and the time;
  `loadWatchSet(file)` reads one to compare with (`watchSet`, `watchSetName`),
  skipping blank and `#` lines and counting a line with no ` = ` as ignored;
  `clearWatchSet()`; `watchSetEntry(row)` gives `{saved, current, differs}`;
  `watchSetMissing()` the set's paths not watched. Each answers in words.
- `WatchlistPanel`: ⋯ > Save values as a parameter set… and Compare with a
  parameter set… (file dialogs); while a set is compared with, a Saved column
  after Value and "Not as saved" in Status, ⋯ offers to watch the set's values
  not watched and, where the device has a Batch, to add the saved values that
  differ to it; a row's menu writes its saved value back directly, a
  selection's go to the Batch. Stop comparing ends it.

## The TelemetryDark style ships with the panels (DS-4, December 2026)

- The Qt Quick Controls style `TelemetryDark`, until now the client's, is a
  module of the library: target `TelemetryUX::style` (in the same export as
  `TelemetryUX::configurator`), URI `TelemetryDark`, version 2.15, static, no
  plugin, under `:/qt/qml/TelemetryDark`, installed beside `Telemetry/UX` with
  its QML and `qmldir`. Link it and call `QQuickStyle::setStyle("TelemetryDark")`
  with `Basic` as the fallback before the first window.
- A host that kept its own copy of the style removes it and links
  `TelemetryUX::style`; the panels work in any style, sized and coloured by it.

## Next and Previous difference, Find and Go to from a menu (H-2 follow-ups, December 2026)

- `HexView::nextDifference(forward = true)`: selects the next run of bytes
  that are edited and not saved or differ from the device's bytes as read -
  forwards from the cursor (a run that starts there included, one it is
  inside or that was just selected passed), backwards from the selection's
  start; no wrapping round. Returns "" when it found one, otherwise why not
  in words, also shown as the notice. F8 and Shift+F8 call it, in the grid
  and anywhere in `HexPane` (its find bar too).
- `FileViewer.differences` says there is somewhere to go, and
  `FileViewer.nextDifference(forward)` switches to Hex and goes there.
- `FileViewer.openFind()` opens the Find of the view in front (Hex, Text,
  Table, or a codec's view), `FileViewer.openGoTo()` the Go to of Hex or
  Text; `findable` and `goable` say whether each has somewhere to act, for a
  host's Edit menu. `HexPane.openFind()`/`openGoTo()`, `TablePane.openFind()`
  and `openFind()` on the Descriptor, Values and JSON views are what they call.

## Values pushed by the device in the Watchlist (SUB-1, December 2026)

- Needs SDK 0fa0849 or later (`ConnectionSession::watch()`, the device's
  `/telemetry/subscribe.bin`).
- While polling runs, the device pushes the Watchlist's whole scalar Fields
  (1, 2, 4 or 8 bytes) in row order, as many as one subscription takes, every
  interval; the other rows are polled as before. Read once never asks for
  pushes. The watch is made again 300 ms after the rows change, and ends with
  Stop, a disconnect, a refusal by the device or when switched off.
- `WatchlistSource` gains optional `pushCapability`, `watch`, `stopWatching`
  and `watchProblem`; `QtConnectionBinding` supplies them over the session.
  A source without them is polled as before.
- A push is shown and published as a `WatchFrame` with operation `ReadMany`
  and the new `pushed` flag, after the frame of a read in flight, so frames
  stay in the order of their `sequence` for a recorder.
- `WatchlistCompletion::missed`: the pushes the device skipped or the link
  lost before this one.
- `WatchPace` gains `pushed`, `pushPeriodMs`, `pushLimit`, `pushesMissed`,
  `pushStale`, `sincePushMs` and `pushRefused`; `DynamicConfiguratorProvider`
  passes them in `watchPace` and adds `watchPushAllowed` (on by default) and
  `watchPushOffered`. `DynamicWatchlist` has `pushAllowed()`,
  `setPushAllowed()` and `pushOffered()`.
- `WatchlistModel::PushedRole` (and `WatchRows`' `pushed`): 0 polled, 1
  pushed, 2 pushed but none for three periods (stale).
- `WatchlistPanel`: a pushed row has the download glyph before its value and
  "Pushed by the device every 100 ms" in its tooltip and its accessible
  description; a stale one "No update for ..." in Status. The status line
  says "24 pushed every 100 ms; 41 polled, a cycle takes 120 ms" (or "65
  values pushed every 100 ms", or "No push for ..."), its tooltip the device's
  limit, the pushes missed and a refusal's reason. The ⋯ menu has "Let the
  device push values".

## A tooltip with no text draws nothing (BUG-FF, December 2026)

- `PlainToolTip` and the `TelemetryDark` style's new `ToolTip` hide their
  background and text while the text is empty. An empty tooltip is a small
  framed box above its item; the owner saw such a box over the Device tree's
  find field, its trigger not reproduced. `PlainToolTip` now has a background
  of its own (the Basic style's look), so the guard holds in any style.
- `EndpointTreeRow`'s value cell opens its tooltip only when the row has
  something to say; the tooltip is named `endpointRowValueToolTip`.

## The Inspector's serial link opens the device's session profile (API-2, December 2026)

- Needs SDK 7b21c7d or later (`SerialTransport::connectToWithEncoded()`).
- `InspectorController::connectSerial()` asks for the device's Encoded profile
  under its next session: written to `/telemetry/session.bin` when the device
  lists it (a firmware built on the SDK's `DeviceServer`), else the session an
  older epoch board names in `read-many.bin`, else the descriptor alone.
  Admission takes the session from the capability either way, as before.
  Boards on the older profile connect unchanged; one on `DeviceServer` (the
  NUCLEO demo from SDK #90) cannot be read through the old `connectTo()`.

## A step in the device's limits (VL-2, December 2026)

- Needs SDK 13cb413 or later (`RuntimeSchema::limits(path).step`, the
  descriptor's advisory Step attribute).
- `value_limits::Facts` carries `hasStep` and `step` (bits in the value's
  type) with `stepText()`; `hint()` says it after the range and before the
  default ("Range 0 to 10 V/V · step 0.5 · default 1", "Step 0.1 °C" without a
  range) and `headerSegments()` adds "step 0.5". `value_limits::stepped(facts,
  text, code, direction)` moves a typed text by one step in the value's own
  type, held to the range; empty without a step.
- `ValueModel::limitsStepped(index, text, direction)` and
  `DynamicConfiguratorProvider::watchEditStep(row, text, direction)` (the
  Watchlist's row, in its own format) give it to QML.
- `ValueCell`: `stepText`, a function(text, direction) the owner sets; with
  it, Up, Down and the wheel over the open editor step the text, write
  nothing until the text is kept, and leave the keys and the wheel alone on a
  value without a step. `steps` says whether the open value has one.
  `EndpointPanel` (Details, the Batch) and `WatchlistPanel` set it.

## The device's Modbus map in Details (MB-1c, December 2026)

- Needs SDK 081a7f6 or later (`ConnectionSession::modbusMap()`, component
  `modbus_wire`). `TelemetryUX::dynamic_configurator` now links
  `Telemetry::modbus_wire`, and its package config looks for it beside
  `workbench`; any SDK prefix with `qt_connection` has it.
- `DynamicConfiguratorProvider`: `modbusMapState` ("absent", "reading",
  "known", "unreadable"), `modbusMapProblem`, `modbusMapSummary` ("unit any ·
  port 502 · high word first · 31 values") and `modbusMapChanged()`;
  `modbusLine(path)` for a value or a Field ("Holding 0x0000 · 40001 · FC
  03/16 · f32 · range 0 to 10 V/V", a struct by its first and last address)
  and `modbusValues(scope)`. `valueProperties(path)` carries `modbus` when the
  map serves the path. `QtConnectionBinding` feeds every provider it makes
  from the session; nothing is read for it.
- `EndpointPanel` shows the Modbus line under line 2 (`endpointModbusLine`,
  right-click "Copy Modbus Line"); `ValueProperties` a Modbus row
  (`valuePropertiesModbus`). A provider without `modbusLine` (the Batch's
  item) shows neither.
- `modbus_rows` (`ModbusMapRows.hpp`, internal): the map joined to the
  descriptor, one row per served value with its path down to the member or
  element, type, unit, range, default, table, addresses, function codes,
  served type and scale, access, origin and the mark of a Field past one
  request - what Details, the Viewer and the export read.
- The export: `modbusExportName(format)` and `exportModbusMap(scope, file,
  format)` on the provider, writing `modbus_export` (`ModbusExport.hpp`,
  internal) - CSV (UTF-8 with a BOM, the unit id and word order on each row)
  or an Excel workbook of its own making (a Map sheet, then a sheet per table
  with a bold header, frozen panes and a filter; a zip of stored XML parts).
  `ModbusExportDialog` (`exportTo(scope)`, `save(file)`, `format`, `folder`,
  `exported(result)`) asks for the format and the file. The Device tree's row
  menu gains `endpointMenuExportModbus`, "Export Modbus Map of "<path>"…",
  only when the device publishes a map; the panel holds the dialog.
- The Viewer: a "Modbus map" codec (`ModbusMapContent`, `ModbusMapView`) - the
  rows with the descriptor of the map's fingerprint (beside the file, the
  connected device's, or one in a device's folder), the entries by Field ID
  without one, another firmware's map said in the warning colour. The file
  list names `/telemetry/modbus.bin` "Modbus map" with the table icon.
- `schema_text::scalarText(ScalarCode)` is public.
- The Inspector example's `TcpDemoServer::setModbusMap(bytes)` serves a
  `modbus.bin`.

## The Modbus map without the device (MB-1c offline, December 2026)

- `ModbusMapFile` (installed, a plain QObject a host makes): `folder` (the
  folder the host keeps a device's copies in), `deviceName`, and the provider's
  own `modbusMapState`, `modbusMapProblem`, `modbusMapSummary`, `modbusValues`,
  `modbusExportName`, `exportModbusMap`, so `ModbusExportDialog` exports from
  either. It reads `telemetry/descriptor.bin` and `telemetry/modbus.bin` in the
  folder. The client's folder is its project's `.telemetry/models/<device>/`,
  apart from the files a Download brings. `ModbusMapFile::keep(folder,
  descriptor, map, error)` writes them from a connection (an unchanged file
  is left alone; no map removes an old copy).
- `modbus_rows::read(descriptorBytes, map)` parses the descriptor itself;
  `modbus_export::save(map, device, scope, file, format)` writes an export.
  The provider and the Viewer's codec use them.

## The device's limits wherever a value shows (VL-3 tails, December 2026)

- `value_limits`: `numberOf(bits, code)` (a scalar's bits as a double);
  `hexText(bits, code)` and `rangeHex(facts)` (an integer's bounds in hex,
  padded to its type's width); `refusal(facts, hex)` and
  `checkText(facts, text, code, hex)` add the hex bounds after the decimal
  words; `spoken(value, unit)` takes a bare unit; `withoutUnit(text, unit)`
  gives the number before a typed unit, or empty.
- `schema_text::summaryText(schema, view, path)`: with a path, a folded
  summary's numbers carry their declared units ("{rateHz 1000 Hz, …}",
  "[0, 0, 0] V/V"); `pathBelow(schema, type, offset, target)` names a member
  by its offset.
- `WatchTraces`: `setRange`, `clearRange` and `beyondWords(path, value)` for
  the Plot's chip mark; the provider feeds them from the device's limits.
- `WatchlistModel`: the Range column (`rangeText`) is in hex for an integer
  shown in Hex, and a change of form tells it; `rowOfName(path)` and
  `rangeBeyondNames()`.
- `DynamicConfiguratorProvider`: `watchRangeBeyond` (the watched paths read
  outside the device's range, for a host's Problems) and `watchRowOf(path)`.
  `BatchItemDetails` and `DynamicBatch`: `defaultsUnder(row)` and
  `resetDefaultsUnder(row)`, the Batch pane's "Reset %Ln values to their
  defaults" as one undo step.
- `ValueCell`: `defaultText` marks the default's entry in a choice list; a
  number typed with the exact declared unit after it is taken as the number
  (`withoutUnit`, `takenText`). The Batch's "+" row takes "factor=2 V/V" and
  "factor=2V/V" the same way.
- `WatchlistPanel`: `revealPath(path)` (Problems' Go to); the Limits form
  shows the device's range and units (`watchLimitsDeviceRange`,
  `watchLimitUnitLow`, `watchLimitUnitHigh`) and its fields step by the
  device's step; Status says the user's bound with its unit ("Above 50 V").
- `TracePlot`: Measure has a Unit column (`plotMeasureUnitTitle`,
  `plotMeasureUnit`); the chip shows its unit (`plotChipUnit`) and a mark
  past the range (`plotChipBeyond`).
- The Viewer's Copy as TSV adds a `unit` column after `value` when any row
  copied declares one. A host that parses that text reads the title line.
- Details' note after a refused Apply says the held value with its unit.

## A push watch the device can take (SUB-1 follow-up, December 2026)

- `WatchlistSource::PushLimits` gains `pushRoom` (the bytes the device's
  largest push leaves for values: its `pushBytes` less the header and the
  count; 0 for no bound) and `every` / `changed` (the modes it offers);
  `PushPlan` gains `changed` and `heartbeatMs`. A source that sets none of
  them keeps today's behaviour: no frame bound, Every.
- The Watchlist takes, in row order, as many pushable values as one push
  holds (8 bytes and the value's width each); the rest stay polled. A device
  that offers only Changed is asked for Changed with a heartbeat of ten
  periods, at least 1 s, and its rows go stale after three heartbeats.

## Arrays of scalars as a grid (DT-1, December 2026)

- `ValueModel`: an array whose elements are scalars or enums shows them
  eight to a grid row, a range row of up to eight elements named by its
  range ("[16…23]"), with the elements' own rows under it; an array longer
  than 1024 elements shows ranges of 1024 of grid rows. Any other array keeps
  one element a row, in ranges of 128 past that. A grid row's type is its
  elements', and its cells are `GridCellsRole` (one map per element: name,
  value, editorText, editable, unsent, beyond, unit, limitsHint, ...);
  `GridRole` marks a grid row, `GridParentRole` an array or range of them,
  and `isGrid(index)` asks it from QML. `indexOfPath("samples[17]")` finds
  the element through its ranges and its grid row; `setScalarText` on it
  edits it as before. A host that walks the rows by name looks inside grid
  rows for an element.
- `GridCells.qml` (in the module): one grid row's cells, as many to a line
  as keep every number whole, with one editor at a time over the cell being
  edited; in offsets mode the "+0 … +7" over an open array's grid rows.
  `EndpointPanel` draws grid rows with it in Details and the Batch pane:
  Left and Right move between cells, Enter or F2 opens one, Tab moves on.
- `ValueModel::unsentCount()` counts values only: one edited element is one
  change, not one for each row above it ("Edited, not applied · 1 change").

## Commands and Services on the Modbus map (MB-1d, December 2026)

Needs an SDK with MB-1d: `modbus.bin` version 2, whose entries name the
endpoint's category and the run's part (`wire/ModbusMapWire.hpp`).

- `modbus_rows::Row` gains `category`, `part` and `withRequest` (whether a
  call's number is written with its request), and `note`, a call part's use in
  words. A Command's or a Service's parts are rows of their own, the part after
  the endpoint's path: `control/Scale#request.value`, `#call`,
  `#response.result`, `#status.number`, `#status.code`; `fieldPath` is the
  endpoint's path. A request member's unit and range are read at the call's
  own path (`control/Move.speed`).
- `modbus_rows::under(rows, "control/Scale")` takes the call's parts;
  `functionCodes()` says 03/16 for a request, 03/06/16 for the number of a call
  without one, 04 for a response and a status.
- `modbus_rows::line()` for a call: its holding registers first, with the call
  number, then its input registers, with the status - "Holding 0x000a–0x000e ·
  40011–40015 · 5 registers · FC 03/16 · call number 0x000e; Input
  0x003e–0x0041 · 30063–30066 · 4 registers · FC 04 · status 0x0040". A table
  of one register shows one address ("Holding 0x0007 · 40008 · ..."), and a
  mark leaves out its address when it is the whole table.
- `EndpointPanel` shows the Modbus line for a selected Command or Service too;
  its accessible description says where a master calls it.
- The export's Note column carries a call part's note ("written with the call
  number, in one FC 16", the result codes). `modbus_map.py verify --write`
  never writes a row whose path has a part (`#`).
- The Viewer's table without a descriptor: the column "Field ID" is
  "Endpoint ID", followed by a new "Part" column ("Field value", "Service
  call number", ...). A host that reads the columns by title reads the new
  names.

## Columns the user arranges (CO-1a, December 2026)

The client's design, `doc/COLUMNS_IN_EVERY_VIEW.md`. This step: the model, the
header's gestures and the Watchlist (List and Tree); the Device tree, Details,
the Batch and the tables follow.

- `ColumnArrangement` (C++, `QML_ELEMENT`, `ColumnArrangement.hpp`): a panel's
  columns (`columns`: id, title, kind, anchor, optional) and what the user
  changed - `order`, `widthEms(id)` (-1 automatic), `visibility(id)` /
  `shownWhen(id, automatic)`; `move()`, `moveBy()`, `setWidthEms()` (quarter
  ems), `fit()`, `setShown()`, `reset()`; `state()` / `restore()`. A column
  nobody touched stays automatic. It is an `UndoTarget`; `reset()` records
  "Reset Columns" (kind `columns`) into the store's history.
- `ColumnStore` (singleton, C++ and QML share one): every arrangement by key -
  `watchlist.list`, `watchlist.tree` so far. A host sets `layouts` at start
  and saves it when `layoutsChanged`; with `history` set, Reset Columns is a
  step of it. Without a host nothing is kept past the process.
- `ColumnHeader.qml`: the gestures over a panel's own titles - drag a gap to
  size the column on its left, double-click it to fit, drag a title to move
  its column (Esc cancels), right-click for the menu (optional columns, the
  panel's own items, Fit, Move Left/Right, Reset Columns); one Tab stop, with
  Left/Right, Ctrl+Shift+Left/Right, Alt(+Shift)+Left/Right, Shift+F10 and
  Esc. The panel gives `cells` ([{id, x, width, title, movable, resizable}]).
- `WatchlistPanel`: `watchColumnLayout` (a `ColumnArrangement`) and
  `watchColumnHeader`; the columns after Name are laid out in the user's
  order (`groupColumns`, `xOf(id)`); a width the user gave applies, never
  under a column's least (numbers never elide) and never past 60 % of the
  list; a width given to Name is its cap. rw and Status may be shown or hidden
  from the header's menu; Min, Max, Mean, Age, Range and Default stay the
  rows' columns (`WatchRows.columns`), offered in the same menu. The header row
  is a new Tab stop between the bar and the rows.

## Columns the user arranges: the Device tree, Details, the Batch pane (CO-1b, December 2026)

- `ColumnHeader.fromRight`: for columns hung from the right edge, the gap left
  of a column sizes it and dragging left widens it.
- `EndpointTreePanel`: `endpointColumnLayout` (key `deviceTree`) and
  `endpointColumnHeader`. Value, Type, rw and the ID column are laid from the
  right edge in the user's order (`groupOrder`, `groupLeft`, `leftOf(id)`);
  Value and Type take the user's width (Value never under 4.2 body heights,
  Type never under three characters, neither past 60 %); rw follows the
  user's word from the menu; the ID column stays the panel's switch
  (`idColumnShown`, NT-1), offered in the same menu, and still gives way
  first. The old one-item header menu (`endpointHeaderMenu`) is gone.
- `EndpointTreeRow.columnOrder`: a row lays its cells in that order. A type
  runs right over blank cells up to the ID column and moves left over blank
  ones into its name's room; the name ends before the first cell that shows
  something; a group's count ends before its ID. In the default order this is
  the layout of before.
- `EndpointPanel`: `detailColumnLayout` (key `columnsKey`, "details" by
  default; the Batch pane's item uses "batch.item") and a `detailColumnHeader`
  on every section's heading, one arrangement for all the sections. Value and
  Type may swap (`typeFirst`), take the user's width, and Type may be hidden or
  shown; `firstX(width)` is where the first column starts, and the rows'
  rooms (`valueRoom`, `restRoom`, `captionRoom`) end there. Each heading is a
  new Tab stop before its table.

## Columns the user arranges: Files, the Batch list, the Viewer, Plot › Measure (CO-1c, December 2026)

Every remaining panel with column titles gets a `ColumnArrangement` and a
`ColumnHeader`; each lays its cells where it works out the user's columns
start, so a row's cells stay under the titles at any indent.

- `DeviceFilesPanel`: `deviceFilesColumnLayout` (key `files`: Name, Size,
  Kind, Access) and `deviceFilesColumnHeader`. `columnX` and `nameRight` are
  handed to every `DeviceFileRow` (new properties `columnX`, `nameRight`,
  `accessShown`); the row's cells are placed, no longer a `RowLayout`, and
  the folder's count of selected files stands at the end of the Name cell.
  Size never under its widest number, Kind never under its title; Kind still
  goes below 360 px and Access stays, unless the user showed or hid them.
- `BatchPanel`'s list: `batchListColumnLayout` (key `batch.list`) and
  `batchListColumnHeader`. # keeps the left end and the row's … × the right;
  Operation (a narrowed one cuts the verb, never the glyph), Item and Outcome
  move and size. `kindX` is still where the first column after # starts.
- The Viewer's table: `FileTableModel::setColumnOrder()` shows the file's
  columns in an order (empty: all, in the file's), and `TableRowsModel` has
  `setColumnOrder()`, `fileColumn()` and `fileColumns` ([{heading, numeric}],
  every column of the file) with `fileColumnsChanged`. The model's columns
  are the shown ones, so Filter, Find, Copy and the sort see only those; the
  sort stays on its file column across an order and ends when it is hidden.
  `TablePane` keeps one arrangement per set of headings
  (`viewer.table.<hash>`) in `tableColumnLayout`, with `tableColumnHeader`
  over the headings; Enter on a title sorts by it.
- `ModbusMapView`: `modbusMapColumnLayout` (key `viewer.modbus`, the map's
  column titles) and `modbusMapColumnHeader`, beside the list and shifted
  with its sideways scroll; the titles and the rows' cells
  (`modbusMapCell_<title>`) follow the arrangement, Copy keeps the map's own
  order.
- `ValuesView`: `valuesColumnLayout` (key `viewer.values`) and
  `valuesColumnHeader` (`fromRight`); Value, Type and rw hang from the right
  edge in the user's order. `ValuesRow` takes `columnX`, `groupLeft` and
  `groupWidth`, and without them lays the default order itself as before.
- `TracePlot`'s Measure table: `plotMeasureColumnLayout` (key `plot.measure`)
  and `plotMeasureColumnHeader`. The swatch and the name keep the left end
  and the × the right; Unit and the figures move, size and hide. `columns`
  is still the count the room allows and the default; `keys` is now the
  figures shown in the user's order; `sharesCells` is gone - a state's
  shares go over `sharesSpan`, the widest run of shown figures without its
  reading and Δ. A figure is never narrower than its widest number.
- `ColumnStore`'s keys now also `files`, `batch.list`, `viewer.table.<hash>`,
  `viewer.modbus`, `viewer.values` and `plot.measure`. Each header is a new
  Tab stop before its rows.

## The Plot reads its own curves (RD-1a, December 2026)

The client's `doc/SHARED_READING.md` (§6a). A value no longer has to be a
Watchlist row to be drawn.

- `DynamicConfiguratorProvider` keeps a second `DynamicWatchlist` over the
  same `WatchlistSource`: its rows are the plotted values the Watchlist does
  not hold, on the device attached, in the Plot's order. A value taken into the
  Watchlist leaves them and one taken out of it while still plotted joins them,
  so no value is read by both; a plotted value the device lacks draws nothing
  until a device has it. Its push is off - the device's one push subscription
  stays the Watchlist's - and it reads with the Watchlist: Read once, Start,
  Stop, the interval, the wake after a write, a Command, a Service or a Batch,
  a lost link and its resume. Its frames feed the Plot's traces and the new
  `plotReadCompleted` signal; `watchCompleted` stays the Watchlist's (a
  recording records the Watchlist).
- `plotReadCount()`: how many values the Plot reads itself; `plotReads()`:
  those rows as a `WatchlistModel`. `watchRevision()` moves with them too.
- `QtConnectionBinding`: the Device tree's previews skip a Field the Plot reads
  whole, as one the Watchlist holds, and take the Plot's frames
  (`plotReadCompleted` to `EndpointPreviews::ingest`).
- `watchActive`, `watchPending` and `watchReadable` are true while either the
  Watchlist or the Plot's own rows are, so Start starts with an empty
  Watchlist and something plotted. `setWatchIndividual` sets both: on a
  device without ReadMany the Plot reads a whole Field a Field at a time too.
- `dropOn(items, "plot")` and `plotPaths()` plot without adding Watchlist rows;
  the plan no longer says "· N join the Watchlist" nor refuses for the
  Watchlist's room, and its Undo is the Plot's step alone (`plot.curves`). The
  refusal for nothing plottable reads "Nothing here can be plotted on this
  device."
- `TracePlot`: a Device tree drop of paths goes through `plotPaths` when the
  provider has it (it joined the Watchlist before), and `dropWords` then says
  "Drop to plot ..."; without `plotPaths` it behaves as before. A curve's
  chip menu has Add to the Watchlist (`plotChipWatch`), "In the Watchlist"
  and off for a value it already holds; not on the Trend.

## Values the device sends without a subscription (SUB-2 (1), December 2026)

The client's ROADMAP SUB-2 (1). A push no subscription of this connection
asked for - another session's, or values a device sends on its own - was
dropped by the session before the UX saw it; it is now counted in Problems
and its values are shown on the rows they belong to.

- Needs telemetry-sdk a4e3f67 or later (SDK #106):
  `ConnectionSession::setUnsolicitedPushCallback()` and `unsolicitedPushes()`.
- `WatchlistSource` gains optional `unsolicited`: a listener for such pushes,
  held by the token it returns; several listeners may each hold one.
  `QtConnectionBinding` supplies it over the session, reading each item as a
  push of the watch is read and leaving out an item of a Field the Watchlist
  could not hold.
- `DynamicWatchlist`: while polling runs, such a push's values go to the rows
  of the whole Fields the Watchlist holds and its own watch does not push,
  and are published in their turn - after a read in flight, as the watch's
  pushes are - as frames with `pushed` and the new `WatchFrame::unsolicited`.
  Not polling, nothing is shown. The Plot's own reads (RD-1a) take them too,
  so a value the Plot reads itself is drawn from them.
- `WatchlistModel::PushedRole` 3: polled, and also sent by the device without
  a subscription in the last `unsolicitedHoldMs` (3 s), or three intervals when
  that is longer; Stop clears it. `setUnsolicited()` sets it. `WatchPace` and
  `watchPace` gain `unsolicited`, the rows marked so now.
- `SessionProblems` raises `session.unsolicited`, a warning: "The device sent
  values without a subscription (N pushes).", its count followed at most four
  times a second, until the connection closes.
- `WatchlistPanel`: a row marked 3 has an arrow into a corner (`ToolIcon`
  `incoming`) where the push mark stands, and "Sent by the device without a
  subscription" in its tooltip and its accessible description; the status
  line's tooltip adds "The device also sends N values without a subscription."
- `TcpDemoServer::sendUnprompted()` writes a whole frame to the client between
  replies, for checks of such pushes.

## One tree's guides and current branch (NT-1, slice 1, December 2026)

The client's ROADMAP NT-1 asks for one tree component in every window. Its first
slice takes what three trees drew each in their own copy:

- `TreeGuides.qml` draws a row's indent guides - one 1 px line under each
  ancestor's chevron, the current branch's brighter. The Device tree's rows,
  Details' trees and the Watchlist's Tree fill their row with it and say where
  the guides start (`origin`), how far apart they are (`step`), where a capped
  step leaves the deeper ones out (`limit`, Details'), the current branch's
  level (`activeLevel`) and whether the row lies in it (`inBranch`). The lines
  keep the object name `indentGuide`, their place and their colours.
- `TreeBranch.js` (`span(view, row, hasChildren, parentRow)`) finds a
  TreeView's current branch - the current row if it is an open branch, else its
  parent - and the rows below it at that level; the Device tree and Details use
  it, the Watchlist its model's `branchSpan()` as before. A branch with no row
  below it has no brighter guide in Details either now, as in the Device tree.

## One key map for the trees (NT-1, slice 2, December 2026)

The second slice of the client's ROADMAP NT-1: the keys the Device tree gives
its rows now work in Details, the Watchlist's Tree and the Viewer's trees too.
`TreeKeys.js` (`handle(event, tree)`) holds the map; a panel gives it an adapter -
its rows, its current row and what to do with them, `ofTreeView()` for a plain
TreeView - and keeps only its own keys (Space, editing, picking, finding).

| Key | What it does |
| --- | --- |
| Home, End | the first and the last row |
| Right | opens a folded branch; on an open one, goes to its first row |
| Left | folds an open branch; otherwise goes to the parent |
| `*`, `-` | opens or folds everything under the row |
| Enter | folds or opens a branch; on any other row, the panel's own action |
| Ctrl+C | the panel's own copy, or the row's path |
| Alt+Shift+C | the row's path |
| Menu, Shift+F10 | the row's menu |
| Alt+Enter | the row's properties, where the panel has them |

What is new where:

- Details: Home and End go to the first and the last row, and Ctrl+C copies the
  row's path.
- The Viewer's `values.bin`, `descriptor.bin` and JSON trees: Right on an open
  branch goes into it, Left on a folded one goes to its parent, `*`, `-`, Home,
  End and Enter work. Ctrl+C still copies the value or the subtree. `*` opens
  branches whose rows are not made yet, and stops opening at 2,000 rows, as in
  Details.
- The Watchlist's Tree: `*` and `-`, through the new
  `WatchRows::setExpandedUnder(row, expanded)`. Its selection, its Home and End
  and its copy stay its own.
- The Viewer's Find, Go to and Replace fields take the focus only while their bar
  is still open. A bar closed at once left the keyboard in its hidden field.
- Files and the Viewer's values and JSON trees draw their rows' names and values
  in the middle of the row again. Since the columns the user arranges (CO-1c)
  they hung half a row too low, cut by the next row. In a narrow JSON tree,
  where Type gives way, "Value" stands over its values again.
- The Viewer's table: a title stands exactly over its cells' text at any zoom;
  it was 2 px off at 100 %.
- The Device tree's keys do not change.
- Device files keeps its own keys: its rows are picked many at a time, and Enter
  opens a file.

## One row menu, one row start (NT-1, slice 3, December 2026)

The third slice of the client's ROADMAP NT-1 makes every window that lists rows
read the same: the menu on a row and the way a row begins.

**The menu.** `RowMenu.qml` is the menu of a row in the Device tree, Details, the
Watchlist, the Batch, Files and the Viewer's trees. A panel declares its own
items in it, `RowMenuItem` and `RowMenuSeparator`, and opens it with
`openAt(item, x, y, tree, row)`; `tree` is the adapter `TreeKeys.js` takes, or
null for a flat list. The menu adds what every tree has.

| Section | What it holds |
| --- | --- |
| 1 | what the row does: watch, plot, add to the Batch, show details, reset, write |
| 2 | Copy; `Copy path` names Alt+Shift+C everywhere |
| 3 | what saves or removes it: export, Remove |
| 4 | Expand all under, Collapse all under, Collapse all |
| 5 | Properties, last |

- An item the row cannot have is not offered (`offered: false`): it takes no room
  and the arrow keys pass it. One it has but cannot use now stays, disabled
  (`able: false`). Before, the arrow keys stopped on hidden items and Enter ran
  them.
- The menu opens at its row from the keyboard. Details' opened at the pointer.
- The Watchlist's menu is made anew at each opening. It kept the row an earlier
  opening on the same row number had seen: after List and Tree were switched, the
  menu of a group offered "Write the default" of the value shown there before.
- The Device tree's menu has fewer items. "Watch" and "Watch all in group" are
  there only for a provider without `dropPlan()`, whose "Add to the Watchlist"
  does the same; "Show IDs in a column" is in the headings' menu only
  (`endpointMenuIdColumn` is gone); Properties is new (`endpointMenuProperties`).
- The Watchlist's Tree and the Viewer's trees can fold from the menu, and the
  Watchlist has Properties (`watchRowProperties`).
- The Batch's items show their keys in the keys' column, not in brackets.
- `TelemetryDark`'s menus keep a small gap above the first item and under the last.

**The row.** The Viewer's descriptor, values and JSON rows begin as the Watchlist's
do: the panel's padding, the indent, the chevron, the kind's glyph at the type
scale's size (it was drawn at 20 px at any zoom), the name; with indent guides,
the current branch's brighter (`BranchGuide.qml`). They and Files draw their fill
with `TreeRowFill.qml`, as the Device tree and Details do.

The Modbus map's "Function codes" heading reads "FC", with the whole name in its
tooltip, the column's menu, the copy and the exports.

## Limit lines on the Plot (VL-3, December 2026)

The Plot draws what bounds a number: its device's range, "max 300 V" and "min 0 V",
and the user's limits from the Watchlist (S4-H), "high limit 250 V" and "low limit
200 V". Dashed lines in the labels' ink, under the curves, the device's in long
dashes and the user's in short ones, each ending in its name and number; two
bounds on one number are one line.

- They are drawn where it is plain whose they are: in a number's own lane, or on
  the shared axis for the focused curve or the only number.
- Auto leaves them out, as before: a steady 230 V would lie flat on an axis of 0
  to 300. The graph's menu has "Fit values to limits" (Shift+A, `fitLimits()`);
  A and Go back return.
- "Show limit lines" in the graph's menu turns them off for that Plot, one step
  with Undo. `WatchTraces::showLimits` is in `capture()`; a state without it
  shows them.
- A curve's and a Measure row's tooltip say the bounds in words
  (`WatchTraces::boundsWords()`), whether the lines are drawn or not.
- A recording has none: it keeps no bounds.

For a host that feeds `WatchTraces` itself: `setRange()` takes the bounds' texts
as the device's type writes them (two optional arguments), and `setLimits()` takes
every limit at once. `TraceView::limitLines` says what the last paint drew.

## Units on a Service's response (VL-3, December 2026)

A response's values show what the reply's type declares, as a request's do: the
unit in its own slot ("8 V"), the range in the tooltip, and a value past it in
the warning colour with "Above the device's range, 0 to 6 V". In Details and in
the Batch's pane, before a call too.

- A path names a Service's request, so the rows read by the reply's type:
  `ValueModel::setReplyLimits(schema)` in place of `setLimits(schema, endpoint)`.
  The descriptor carried these limits already; the device needs no change.
- A default and a step the type declares are not shown: a reply is never written.
- A request and its response share one unit slot, so their digits end at one x.
- Properties (Alt+Enter) on a response's row shows that value: the name as
  Details says it ("control/Scale response: result"), its type, unit and range,
  and its line in the device's Modbus map (`replyProperties(row)`). It showed
  the Service's own path before. The name is no path, so it has no Copy.
- The Modbus map's rows of an answer, and its CSV and workbook, have the unit
  and the range too.
- Needs telemetry-sdk e9744e8 or later (SDK #115): `RuntimeSchema::limits(type, member)`.

## A connection made in QML (S1-B, December 2026)

A program with the panels needs no C++ of its own for the device:

```qml
import Telemetry

TelemetryWindow {
    TelemetrySession { id: dev; host: "127.0.0.1"; port: 5577; autoConnect: true }
    EndpointTreePanel { provider: dev.provider }
}
```

- `TelemetrySession` owns what a host made by hand: the SDK's
  `ConnectionSession`, `QtConnectionBinding`, a provider and a `TrendHistory`.
  Each stays reachable; a host that makes its own in C++ changes nothing.
- The panels keep `provider:`. `session:` beside it would be a second way to say
  the same, and a panel without either would fail only when used.
- `TelemetryWindow` is an `ApplicationWindow` in the panels' colours: without its
  palette the controls beside the panels take the desktop's.
- One target, `TelemetryUX::qml` (component `qml`, built with
  `TELEMETRY_UX_BUILD_QT_CONNECTION`), brings the panels, the connection and the
  `TelemetryDark` style, and registers the QML types itself: no
  `registerQmlTypes()` call.
- `TrendHistory` is a QML type of `Telemetry.UX` too.
- The example: [examples/qml_session](examples/qml_session/README.md).
- The SDK pair is telemetry-sdk 4365eff; the new check needs its
  `qt_device_server`, the library does not.

## One value by its path, for a widget of one's own (S1-C, December 2026)

```qml
TelemetryField { id: voltage; session: dev; path: "measure/Voltage" }
Label { text: voltage.text + " " + voltage.unit }
```

- `TelemetryField` gives a value's text, number, unit and range, whether its
  reading is good and why not, and `write()` with the device's read-back. The
  plan called it `field(path)`; as an element its reading ends with the widget
  that shows it, and its path may be bound.
- Every field of a session is read by one reader, the Watchlist's own machinery
  with no panel: grouped reads at `fieldInterval`, a path once however many show
  it. It polls; the device's one push subscription stays the Watchlist's, which a
  second one would silently replace.
- `allowChanges` is enough for `write()`: the widget is the program's own. A
  panel still asks the person for each connection.
- `wanted` is what a control binds to (`Slider { value: gain.wanted ?? 0 }`):
  what was last asked until the device has it and it is read back, the device's
  value otherwise. Each property has a change signal of its own, so a control
  that holds a place of the person's is not set back by something else.
- A Watchlist row's write of what the device holds already sends nothing and is
  confirmed, "Nothing to write 14:02:11 · device/Config.Gain is 2 already"; it
  was "not written: refused 14". `watchWriteEndedNs()` (C++) is when the device
  last answered a row's write, on the clock of `WatchFrame::startedNs`.
- `TelemetrySession.watchPaths` fills the Watchlist once the first device is
  there; a group's path gives all its values.

## A device and its window to start from (S1-D, December 2026)

- [Your device in 15 minutes](doc/YourDeviceIn15Minutes.md) and
  [examples/qt_device](examples/qt_device/README.md): a device run on this computer
  and a window with a `TelemetryField`, a slider and two panels.
- `tools/create_project.py --target qt-device` makes a project out of it. The other
  targets are as they were.
- The `TelemetryDark` style has a `Slider`: Basic's, which a program got before,
  marks the part passed darker, lost on a dark window.

## Commands and Services by path, for a button of one's own (DQ-1a, December 2026)

```qml
TelemetryCommand { id: restart; session: dev; path: "system/Restart" }
Button { enabled: restart.available && !restart.busy; onClicked: restart.execute() }
```

- `TelemetryCommand.execute(request)` and `TelemetryService.call(request)` take the
  request as an object by its members' names, over the SDK's
  `ConnectionSession::endpoint(path).call()`. `response` is the Service's answer the
  same way.
- `outcome` tells a call the device refused from one whose reply was lost
  (`Unknown`: it may have run). Nothing is repeated by itself, and a second call while
  one is on its way is not made.
- `TelemetrySession.allowChanges` is the gate, as for `TelemetryField.write()`.

## One reader for a session's elements, and a plot declared (DQ-1b, DQ-1c, December 2026)

```qml
TelemetryPlot { session: dev; paths: ["measure/Voltage", "measure/Current"]; interval: 100; timeSpan: 60000 }
```

- `TelemetryPlot`, with `TelemetryCurve` for a curve's colour, multiplier and offset,
  is the Plot over readings of its own: no `WatchlistPanel`, `plotPaths()` or
  `startWatch()`. `TelemetryTraces` is the same without the picture, for a `TracePlot`
  laid out by the program.
- `TracePlot.curvesFixed` (off): the curves are the program's, so the Plot takes no
  drop and shows no ×, Remove or Delete. The looks, the view and Measure stay the
  person's.
- A path is read once for every field and plot of a session, at the shortest
  interval anyone asks for, and from the panels' Watchlist where that reads it as
  often. `TelemetryField.interval` is new; 0 keeps the session's `fieldInterval`.
- The Plot's axis says "Time since reading started", where it named the Watchlist.

## Recordings, an optional component (DQ-1e, December 2026)

- `TelemetryUX::recording` (component `recording`, `TELEMETRY_UX_BUILD_RECORDING=ON`,
  off by default): the Telemetry Client's recording store and history reader, moved
  here so any program can keep and read recordings. QtCore and QtSql only; a program
  without it links no SQL.
- Moved from the Client: `telemetry_client::` is `telemetry::recording::`,
  `RecordingContext::projectRoot` and `relativeDatabase` are `folder` and `file`, and
  `file` is any name ending in `.sqlite` inside the folder rather than
  `devices/<source>/recordings/<name>.sqlite`. The file format is the same.

## Recording and history from QML (DQ-1f, December 2026)

```qml
import Telemetry.Recording
TelemetryRecorder { session: dev; file: "measurements.sqlite"; paths: ["measure/Voltage"]; active: true }
```

- `TelemetryUX::qml_recording` (component `qml_recording`, built when both
  `TELEMETRY_UX_BUILD_QT_CONNECTION` and `TELEMETRY_UX_BUILD_RECORDING` are on):
  `TelemetryRecorder`, `TelemetryHistory`, `TelemetryHistoryPlot`
  ([lib/recording/README.md](lib/recording/README.md)).
- `RecordedTraces` came from the Telemetry Client: `ProjectState` is a folder
  (`setFolder()`), a host with a layout or words of its own overrides `accepts()` and
  `words()`. `RecordedValues` describes a device's values for a recording and
  `recordedFrame()` makes a completed read one; the Client's Watchlist recording uses
  both.

## The controls a window of one's own takes first (DQ-1g, December 2026)

- `TelemetryDark` has `Switch`, `RadioButton`, `ProgressBar`, `Dial`, `RangeSlider`,
  `TextArea` and `GroupBox` too. A program got Basic's before, sized for touch and with
  the part that is on or done darker than the rest, lost on a dark window.
- They read the colour roles and the type scale as the others do, are worked by the
  keyboard with the focus ring, and say on, off and disabled by more than a colour.
  `ProgressBar` stands still where motion is reduced.
- What is still Basic's: delegates, `Tumbler`, `DelayButton`, `PageIndicator` and the
  containers, which take the window's palette (`TelemetryWindow`).

## A whole array, and its picture (DQ-1d, December 2026)

```qml
TelemetryArray { id: wave; session: dev; path: "scope/Samples"; interval: 200 }
TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }
```

- `TelemetryArray` reads an array of numbers in one request, once for everyone who
  shows it, the next when the last has come. `TelemetryField` still reads one value of
  it (`scope/Samples[3]`).
- `TelemetryArrayPlot` draws it as a line or as bars with a place for each number, a
  cursor and an axis that widens at once and narrows slowly. `TelemetryArrayView` is the graph
  alone, for a picture of one's own.
- An array past one transfer waits for FP-1. A spectrum computed here does not exist:
  what is drawn is what the device gave.

## The elements read through as a whole (DQ-1h, December 2026)

- [doc/QmlElements.md](doc/QmlElements.md) has every element, its properties and what
  holds for all of them. The tables that stood in `examples/qml_session` are there.
- One name for one idea: `TelemetrySession.error` and `RecordedTraces.error` are `problem`,
  as everywhere else. `TelemetrySession.history` is `trendHistory`: it is a `TrendPanel`'s,
  and a history is a recording's now.
- `TelemetrySession.reconnectInterval` (0, off): a connection that ended, or could not be
  made, is made again after it, from `open()` until `close()`. A recorder nobody watches
  needs it. No write or call is ever repeated.
- `form: TelemetryArrayPlot.Bars`, the element's own enum.

## The libraries in order (AC-1, December 2026)

- **One life for every element.** `SessionElement` is the base of `TelemetryField`,
  `TelemetryArray`, `TelemetryCommand`, `TelemetryService`, `TelemetryTraces` and
  `TelemetryRecorder`: what hears their signals may destroy them, move them or end the
  session. A session destroyed leaves the last reading and says it is not available.
- **One typed reader.** `ValueReader` took the place of a hidden provider for each
  interval. Why a reading failed is said in the library's common words ("the device did
  not answer in time").
- **Layers as targets** ([doc/Layers.md](doc/Layers.md)): `TelemetryUX::core`, `values` and
  `reading` are new, Qt Core alone; `TELEMETRY_UX_BUILD_READING` builds them without the
  panels. What was linked before links as before. Their files moved from
  `lib/qml/Telemetry/UX` to `lib/core`, `lib/values` and `lib/reading`; an installed header
  is where it was, `<Telemetry/UX/…>`. A project that adds this one by its directory adds
  the root or `lib`, not `lib/qml`.
- Any option alone installs a package that is found: recordings without the panels did not.
- **A history is a file, a look into it is each plot's.** `TelemetryHistory` has `file`,
  `recorder` and `filePath`; `runs`, `run`, `values`, `selectRun()`, `selectAllRuns()` and
  `problem` are `TelemetryHistoryPlot`'s, so two plots of one history no longer share a run, a
  zoom and their curves. `TelemetryHistoryTraces` is a plot's look without the picture.
  `TelemetryHistoryPlot.paths` changed later is drawn at once.
- `RecordedTraces` tells its signals from a turn of the event loop of its own; its
  properties are never behind.
- **Reasons a program compares.** Every element and the session have `status`, and
  `TelemetryField` has `writeOutcome`: `Telemetry.Ok`, `Telemetry.NoDevice`,
  `Telemetry.Refused` and the others, one set of names for all
  ([doc/QmlElements.md](doc/QmlElements.md#what-holds-for-all-of-them)).
  `TelemetryCall.Done` and its like are `Telemetry.Done`. A write that waited when the
  connection ended says it was not sent; it said the device had not confirmed it.
- `ArrayView` is `TelemetryArrayView`, as every element of `import Telemetry` is named.
- **One tree model, one Find, one view for the file viewers.** The JSON, Descriptor and
  Values viewers share `LazyTreeModel` (the model), `tree_find` (Find, the ranges of a long
  container), `tree_copy` (the copies' frame and words), and in QML `DecodedTreeView` over
  `HouseTree`. Nothing changes in what they show or do. For a program that reads their
  C++ or QML: `JsonTreeModel::Node`, `DescriptorTreeModel::Node` and `ValuesTreeModel::Node`
  are the same names for `JsonNode`, `DescriptorNode` and `ValuesNode`;
  `JsonTreeModel` and `ValuesTreeModel` take their shared roles from `TreeRoles`
  (`JsonTreeModel::ValueRole` still reads), and the Values-only roles are `ValuesRole`, no
  longer `Role`. `JsonView`, `DescriptorView` and `ValuesView` keep `focusContent()`,
  `openFind()`, `current()` and `findText`; `hasCurrent`, `copyNote`, `copyAs()`,
  `copyPath()`, `applyFind()`, `showFound()` and `openMenu()` are now the `decodedTree`
  inside them, which a host did not call. The words of Find and of a cut copy are
  translated under `DecodedTreeView`, `TreeFind` and `TreeCopy`, not the three views.
  Copy path on a Descriptor row copies nothing when no row is current (it copied an empty text).

## A device behind a serial port, from QML (AC-1g, December 2026)

- `TelemetrySession.link` takes another way to the device than `host` and `port`:
  `SerialLink { portName: "COM6"; baudRate: 115200 }` of `import Telemetry.Serial`
  ([doc/QmlElements.md](doc/QmlElements.md#over-a-serial-port)). Without a link the
  session connects over TCP as before.
- The module is the package's `qml_serial` component, built with
  `TELEMETRY_UX_BUILD_SERIAL`, off by default. It needs Qt Serial Port and an SDK
  installed with `qt_serial_transport`. A program without it links nothing of either.
- It needs the SDK release in which `ConnectionSession::connectTransport()` takes any
  medium. The SDK's own serial checks (`read_many_serial`) stay where they are.

## The panels keep the extension points that work (UX-2, December 2026)

A public panel's member stays when it works (setting it changes what the panel shows or
does, or the signal is emitted when its event happens), is documented in the panel's header
comment and the module README, and a check sets it or hears it. A member that does nothing,
a signal never emitted, a second name for one act, a helper a model already offers, or a
second implementation never reached is removed. A host that still sets a removed property
fails when its QML loads (an unknown property); one that calls a removed function or connects
to a removed signal fails when that line runs. Nothing else about the panels changes.

| Removed | Use instead |
| --- | --- |
| `EndpointPanel.framed`, `EndpointPanel.scrolls` | Nothing: neither changed anything (the panel has no card and always scrolls as one column). Delete the line. |
| `EndpointPanel.emptyResponseText` | Nothing: nothing read it; a response before its call shows its structure with an en dash. |
| `FileViewer.saveAsRequested(localFile)` | Nothing: it was never emitted; "Save a copy as..." writes the copy itself. Connect to nothing. |
| `FileViewer.saveEditedCopy()` | `FileViewer.saveCopy()`, the same act. |
| `EndpointTreePanel.dragPaths(index)` | The model's `pathOf(index)` and `isGroup(index)`: an endpoint's path, or every endpoint's under a group, in the model's order. (`WatchlistPanel.dragPaths(row)` stays: the panel uses it.) |
| `EndpointTreeRow.tableMode` | Nothing: the row is the table row; the second (two-line) layout was never drawn. `twoLines`, `narrow` and `hasMetadata` of the row go with it. `EndpointTreeRow` is a delegate of `EndpointTreePanel`, not an extension point. |

Kept, for hosts: `EndpointPanel.groupRevealRequested(path)` (emitted on every breadcrumb;
the way a host without a `revealGroup` provider follows it, now heard by a check),
`headerComponent`, `footerComponent`, `actionsComponent`, `infoPrefix`, `title`, `emptyText`,
`refusalText`, `contextHelp`, `progressShown`, `categoryFilter`, FileViewer's request signals,
and the `framed` of `WatchlistPanel` and `EndpointTreePanel`. Internal helpers that were never
reachable (`EndpointPanel.closeRootRow`, the Watchlist row's `finishEdit`, `pencilRoom`, the
row's `foldedPreview`) are gone without a replacement.

## One client API in the SDK (SDK-1 / UX-1, December 2026)

The SDK now has one `client::ValueStatus` and one set of operation names in its four
clients (C++ Static and Dynamic, JS Static and Dynamic). Every outcome a program sees
is the same; what changes is source.

- `client::ValueStatus { Ok = 0, Stale = 1, NoValue = 2, InvalidPayload = 4 }`
  is the only value status. `dynamic::ValueStatus`, `read_many::ValueStatus` and
  `batch::ValueStatus` are that type. `StaticValueStatus` and the JS `BatchValueStatus`
  are gone; say `ValueStatus`.
- `TypeMismatch` is removed from the value status. No client produced it for a current
  binding (its three sites ran only after `isCurrent()` had passed), and they now report
  `Stale`. Code that named it stops compiling: delete the branch. Here that was the
  `"TypeMismatch"` words in `DynamicBatch.cpp` and a case in `QtConnectionBinding.cpp`.
- The numbers are explicit and fixed: 3 (the old `TypeMismatch`) is reserved and never
  produced, and `InvalidPayload` keeps the 4 it always had in the Dynamic client. This is
  why: the recordings store the number (`value_status` in the `batches` and `samples`
  tables, and the gap-event text), so every existing recording keeps its meaning, with no
  schema change and no reader mapping. Only the SDK's Static clients' `InvalidPayload`
  moves, from 3 to 4, and nothing here stores a Static client's number.
- JS Dynamic: `readField` -> `read`, `writeField` -> `write`, `writeFieldPreserving` ->
  `writePreserving` (`web/Provider.js` and the web tests).
- C++ Dynamic: `readField` -> `read`, `writeField` -> `write`. The Inspector and Workbench
  models keep their own `readField(binding, callback)`.
- Admission: JS Static `openSession(session, header)` is `admit(header, session)` (the
  arguments swap) and `invalidateAdmission()` is `invalidate()`; C++ loses
  `admitDescriptor`, `invalidateAdmission` and the client-level `confirmSessionClosed`
  (use `confirmQuiescence`); JS Static loses the client-level `confirmSessionClosed` too.
  The Backend hook `confirmSessionClosed` stays.
- There are no deprecated aliases.

## Panels take typed contracts: the base, and the Modbus map first (UX-4a, December 2026)

The first of the typed panel contracts of the API design (section 3): a *facet* is one
capability a panel reads, an abstract QObject a `.qml` file can type a property with, so
qmllint checks each member and a backend of anyone's own (no provider, session or
protocol) implements it. This step brings the base and one facet; the others follow.

- `PanelFacet` (`connected`, `busy`, `allowMutations`, `history`, `changed()`),
  `PanelProvider` (what a host hands a panel as `provider`: `modbusMap`, `changed()`) and
  `ModbusMap` are `Telemetry.UX` types, not creatable from QML, installed as
  `<Telemetry/UX/PanelFacet.hpp>`, `PanelProvider.hpp` and `ModbusMap.hpp`.
  `DynamicConfiguratorProvider` derives from `PanelProvider`; `ModbusMapFile` from
  `ModbusMap`.
- **`ModbusMap`**: `state` ("absent", "reading", "known", "unreadable"), `problem`,
  `summary`, `line(path)`, `values(scope)`, `exportName(format)`,
  `exportTo(scope, file, format)` and the signal `changed`. The provider's is
  `provider.modbusMap`, an adapter that forwards to the provider's methods.
- `ModbusExportDialog` takes `modbusMap` (a `ModbusMap`) in place of `provider`:
  `modbusMap: device.modbusMap`, or `modbusMap: projectCopy` for a `ModbusMapFile`. An
  object that is no `ModbusMap` is refused by the property; null says "There is no
  device to export from." A host that set `provider:` on it fails when its QML loads.
  Every `objectName` is kept.
- **The provider's QML members that the facet carries are gone**; their C++ methods stay.

| Was (QML) | Now |
| --- | --- |
| `provider.modbusMapState`, `modbusMapProblem`, `modbusMapSummary` | `provider.modbusMap.state`, `.problem`, `.summary` |
| `provider.modbusLine(path)` | `provider.modbusMap.line(path)` |
| `provider.modbusValues(scope)` | `provider.modbusMap.values(scope)` |
| `provider.modbusExportName(format)` | `provider.modbusMap.exportName(format)` |
| `provider.exportModbusMap(scope, file, format)` | `provider.modbusMap.exportTo(scope, file, format)` |
| `provider.modbusMapChanged()` as a QML signal | `provider.modbusMap.changed()` (the C++ signal `modbusMapChanged()` stays) |
| `ModbusMapFile.modbusMapState`, `.modbusMapProblem`, `.modbusMapSummary` | `.state`, `.problem`, `.summary` |
| `ModbusMapFile.modbusValues`, `.modbusExportName`, `.exportModbusMap` (QML) | `.values`, `.exportName`, `.exportTo`; the old names stay in C++ |
| `ModbusMapFile.modbusMapChanged()` | `ModbusMapFile.changed()` (also for `folder` and `deviceName`) |

- `EndpointPanel` and `EndpointTreePanel` read the Modbus line, the count and the dialog's
  map through `provider.modbusMap`; a provider without one (the Batch's item, a fake) shows
  none, as before. `ModbusMapFile` also answers `line(path)` now.
- `provider.modbusMap.changed()` is the provider's `modbusMapChanged()`, its
  `historyChanged()`, and its `stateChanged()` only when `connected`, `busy` or
  `allowMutations` moved; the provider's own `stateChanged()` is still one notification for
  everything else.
- Not done here, on purpose: `PanelProvider::statusText` (the provider's `statusText` stays
  as it was until the facets that read it arrive), the other facets and the panels'
  own typed facet properties (`modbusMap` on the panels follows with them).

## The Plot and the Batch take typed contracts; a program feeds the Plot its own samples (UX-4e, December 2026)

Two more facets of the API design (section 3), the panels typed on them, and the owner's Q12.

- **`PlotFeed`** (`traces`, `canAdd`, `checkPath(text)`, `addPaths(lines)`) and **`BatchList`**
  (`items`, `count`, `selection`, `pending`, `canExecute`, `select(row)`, `execute()`, and
  the optional `item`, `supported`, `status`, `attention`, `kinds`, `limits`, `transfers`,
  `resumeFrom`, `canAdd`, `canExecuteFrom`, `executeFrom`, `remove`, `move`, `moveTo`,
  `clear`, `duplicate`, `checkDuplicate`, `checkPath`, `addPaths`, `itemCount`,
  `removeItems`, `lines`, the signal `finished`) are `Telemetry.UX` types, not creatable
  from QML, installed as `<Telemetry/UX/PlotFeed.hpp>` and `BatchList.hpp`. `PanelProvider`
  gains `plot` and `batch`; `DynamicConfiguratorProvider` provides both.
- **`TracePlot`** takes `plot` (a `PlotFeed`, defaulting from `provider.plot`) and `traces`
  (now typed `WatchTraces`, defaulting to `plot.traces`); `provider` stays optional.
  `TracePlot { traces: x }` still works (the history Plot, `TelemetryPlot`). `adds`
  (the "+ Value" chip) is now `plot.canAdd`. **`PlotAddChip`**: its `plot` is now the
  `PlotFeed`; the `TracePlot` it sits in is `tracePlot` (it was `plot`). **`BatchPanel`** takes
  `batch` (a `BatchList`, defaulting from `provider.batch`); `provider` is no longer
  `required`. **`BatchAddRow`** takes `batch`; `provider` is still what lists the paths typed
  (a `PathCompletionSource`) and may be left out when the list adds nothing.
- **`BatchList.canAdd`** (not in the design's 3.3) is off by default: the "+" row is
  shown only where a list can add by path - as `PlotFeed.canAdd` offers "+ Value". It
  replaces the old test that the provider had a function `addBatchPaths`.
- **`BatchList.repeatWords(row)`** (not in the design's 3.3; added when the "send again?"
  confirmation of #246 met this contract) names, as a question, the items that executing
  from `row` would send again although they may already have run. The panel asks it first
  and sends at once only when it is empty, which is the default. A list that offers
  `executeFrom` after a lost reply should implement it, or a repeat goes out without asking.
- `BatchList.item` is typed `QObject*` until `EndpointDetails` exists (UX-4c); it becomes
  that type then.
- `BatchPanel` moved an item by `moveBatchTo`, or one place at a time when the provider
  had no `moveBatchTo`; a `BatchList` answers `moveTo` (false by default), so a list
  that offers only `move` no longer gets dragged items: implement `moveTo`.
- **The provider's QML members that the facets carry are gone**; their C++ methods stay.

| Was (QML) | Now |
| --- | --- |
| `provider.batchCount`, `batchSelection`, `batchStatus`, `batchAttention`, `canExecuteBatch`, `batchKinds`, `batchLimits`, `batchTransfers`, `batchResumeFrom` | `provider.batch.count`, `.selection`, `.status`, `.attention`, `.canExecute`, `.kinds`, `.limits`, `.transfers`, `.resumeFrom` |
| `provider.batchItem` | `provider.batch.item` |
| `provider.selectBatch(row)`, `executeBatch()`, `clearBatch()`, `removeBatch(row)` | `provider.batch.select(row)`, `.execute()`, `.clear()`, `.remove(row)` |
| `provider.moveBatch(row, delta)`, `moveBatchTo(row, to)`, `duplicateBatch(row)`, `checkDuplicateBatch(row)` | `provider.batch.move(...)`, `.moveTo(...)`, `.duplicate(row)`, `.checkDuplicate(row)` |
| `provider.executeBatchFrom(row)`, `canExecuteBatchFrom(row)` | `provider.batch.executeFrom(row)`, `.canExecuteFrom(row)` |
| `provider.checkBatchPath(text)`, `batchItemCount(lines)`, `batchLines()` | `provider.batch.checkPath(text)`, `.itemCount(lines)`, `.lines()` |
| `provider.checkPlotPath(text)`, `provider.plotPaths(lines)` | `provider.plot.checkPath(text)`, `provider.plot.addPaths(lines)` |
| the provider's `stateChanged()` as the Batch's change | `provider.batch.changed()` (one for every `stateChanged()`, as the panel heard it), `provider.batch.finished()` for `batchFinished()` |

- **Still QML members of the provider, for now:** `batchItems`, `batchSupported`,
  `batchPending`, `addBatchPaths`, `removeBatchItems` and `watchTraces`, because panels not
  yet on facets read them (the Device tree, the Watchlist, `Configurator`, two examples).
  They go with those panels (UX-4f); `provider.batch.items`, `.supported`, `.pending`,
  `.addPaths`, `.removeItems` and `provider.plot.traces` are the facet's names.
- A drag from the Device tree is planned and taken by the `drops` facet (`TreeDrops`, UX-4b):
  `TracePlot.drops` and `BatchPanel.drops` default from `provider.drops` and call
  `drops.plan(items, "plot"|"batch")` and `drops.drop(items, ...)`, not `provider.dropPlan`/`dropOn`.
  A host that set `provider` needs nothing; one with its own provider sets `drops`. "Add to the
  Watchlist" on a curve's menu stays on `provider` until the Watchlist's facet (UX-4d).

### Q12: `WatchTraces::append(path, reading)` and a burst

```cpp
void append(const QString& path, TraceReading reading);
void append(const QString& path, std::span<const TraceReading> readings);
```

A program's own numbers on the live Plot, with no `WatchFrame`, protocol ID or `setPaths`:
the same ten minutes and 65,536 readings a path and 256 MB (16,777,216 readings) together as
every trace, the oldest first. `ns` is the sample's time on the steady clock (`nowNs()`), the
anchor (wall clock at one steady instant) is set by the first reading; only the GUI thread
may call it (asserted in a debug build); one revision per call. `setRecorded` and
`appendRecorded` remain for recordings only. See the module README and the header comment
for the time base, the threads and the memory limit in full.

### What a client changes (read-only list)

`telemetry-qt-client` (read at 0d5b6f6, nothing changed there) moves with the facets, not in
this step: its QML names that move are `device.watchTraces` and `BatchPanel`/`TracePlot`
lines. `device.watchTraces` stays a QML member of the provider until UX-4f, so the client
keeps working unchanged until it moves.

| File:line | Now | When the client moves |
| --- | --- | --- |
| `app/qml/Main.qml:39`, `:1034`, `:1036`, `:1161` (twice `:1162`) | `device.watchTraces` (`property var lastPlotTraces`, `capture()`, `restore()`) | `device.plot.traces` |
| `app/qml/PlotDock.qml:16`, `:26` | `device.watchTraces`; `TracePlot { traces: device.watchTraces }` | `device.plot.traces`; `TracePlot { plot: device.plot }` (or keep `traces:`) |
| `app/qml/ExtraPlotDock.qml:19`, `:26`, `:31` | `device.watchTraces.newPlot(extra)`, `.history` | `device.plot.traces.newPlot(extra)`, `.history` |
| `app/qml/ExtraPlotDock.qml:36`, `app/qml/HistoryContent.qml:58` | `TracePlot { traces: ...; provider: ... }` | unchanged (`traces` still sets it); the history Plot has no feed |
| `app/qml/TrendContent.qml:14` | `device.watchTraces.plotted` | `device.plot.traces.plotted` |
| `app/qml/BatchDock.qml:17` | `BatchPanel { provider: device }` | unchanged (`batch` defaults from `provider.batch`) |
| `tests/ProjectWorkflow.cpp:278-299` | QML strings `device.watchTraces.plot(...)`, `.unplot`, `.setAppearance`, `.plotted` | `device.plot.traces...` |
| `tests/*.cpp` (Batch, Lifecycle, KeyboardWalk, KindWords, RowMenus, ValueLimitsCheck, StampMeasure, checks) | C++ calls on the provider: `batchCount()`, `selectBatch`, `executeBatch`, `plotPaths`, `watchTraces()` | unchanged: the C++ methods stay (Q6) |

## One name for why, one for how it ended, one for how often (UX-3, December 2026)

Three rules for names in the UX library, one commit each. QML names fail when the line
runs, not when the host builds, so search the host for every old name below. Nothing else
changes: the words, the look and the behaviour stay.

### R1: a sentence saying why something cannot be done is `problem`

`problem` is empty when there is none; a qualified one is `<thing>Problem`. `error` names
only a severity (`Theme.error`, the Log's `errorCount`).

| Was | Now |
| --- | --- |
| `CapabilityContent.error`, `DescriptorContent.error`, `JsonContent.error`, `ModbusMapContent.error`, `ValuesContent.error` | `problem` |
| `DeviceFilesModel.error` | `problem` |
| `FileContent.error`, `FileContent.codecError` | `problem`, `codecProblem` |
| `QtConnectionBinding.lastError` | `problem` |
| `QtConnectionBinding.presentationError`, `DynamicConfiguratorProvider.presentationError` | `presentationProblem` |
| C++ `RecordingHistory::error()`, `HistoryReader::error()` | `problem()` |

Not renamed here: the SDK's `ConnectionSession::lastError()` (it stays), and the map keys
`error` of `exportModbusMap` and `watchEditPreview`, which change with the provider's own
facets.

### R2: how something asked ended is a `Telemetry.Outcome`

One enum, `Telemetry.Outcome`, gains `Differs`, appended: `None, Done, Accepted, Refused,
Unknown, Differs`; the others keep their numbers. `Unknown`: it was sent or ran and what
it did is not known, never a refusal. `Refused`: not done, and known not done (refused
here, never sent, or refused by the device). `Differs`: written, and the device read back
another value. "On its way" is a boolean (`writing`, `busy`), not an outcome.

| Was | Now |
| --- | --- |
| `TelemetryField.writeProblem` (and `writeProblemChanged()`) | `writeOutcomeText` (and `writeOutcomeTextChanged()`) |
| Watchlist row role `writeState`, a string: `""`, `"pending"`, `"confirmed"`, `"differs"`, `"unconfirmed"` | role `writeOutcome`, an `Outcome`, and role `writing`, a bool: `""` is `None`; `"pending"` is `writing` with `None`; `"confirmed"` is `Done`; `"differs"` is `Differs`; `"unconfirmed"` is `Unknown`. A refused write is `None`: the row's held text says so |
| C++ `WatchlistModel::WriteStateRole`, `setWriteState(row, state, written)` | `WriteOutcomeRole`, `WritingRole`, `setWriteOutcome(row, outcome, writing, written)` |
| `operationOutcome` map and `LogModel::record` key `result`, a string: `"pending"`, `"ok"`, `"doubt"`, `"refused"`, `"failed"` | `result`, an `Outcome` number: `"pending"` is `None`; `"ok"` is `Done`; `"doubt"` is `Unknown` (the reply was lost, or the write was not read back), `Differs` (read back another value) or `Accepted` (a Command the device took, not finished); `"refused"` and `"failed"` are both `Refused`. A string is no result: `LogModel` then reads the event's `severity` |
| C++ `LogModel::severityOf(const QString&)` | `severityOf(const QVariant&)`, the same severities: `None` and `Done` Info; `Accepted`, `Unknown` and `Differs` Warning; `Refused` Error |

The Log's words are kept: a request that never got an answer still reads "failed · why", and
a lost reply "not confirmed · why"; only the number differs. The Log's `failed` and
`Refused` merge because they mean the same: the SDK's backends complete a request lost after
its handoff to the transport as `OutcomeUnknown`, whatever the cause, so every other
unsuccessful status is a request that never went out. The rule "unknown after sending is
never a refusal" holds at that source, and the provider keeps it.

Not renamed here: the provider's own sentences and Watchlist members (`writeOutcome`,
`commandOutcome`, `serviceOutcome`, `watchWriteKind`, `watchWriteOutcome`, `watchWriteAt`),
which change with the provider's facets so no name changes twice.

The panels do not import the Telemetry elements, so `WatchlistPanel` names the three numbers
its rows use (`outcomeDone`, `outcomeUnknown`, `outcomeDiffers`); `tests/qml_layout` holds
them to the enum.

### R3: how often is `interval`

A property that says how often something is done is `interval`, or `<thing>Interval`, in
milliseconds with no unit in the name, as `Timer.interval` and the elements' `interval`.
Every other time keeps its unit: spans and ages (`spanSeconds`, `previewAgeMs`,
`lastReadMs`), moments (`cursorUtcMs`, `writtenAt`), map keys (`achievedPeriodMs`), and C++
parameters and structs (`timeoutMs`).

| Was | Now |
| --- | --- |
| `DeviceFileLive.periodMs` (C++ `periodMs()`, `setPeriodMs()`) | `interval` (`interval()`, `setInterval()`); `DeviceFileLive::minimumPeriodMs` is a C++ constant and stays |
| `EndpointTreePanel.previewIntervalMs` | `previewInterval`. The client's saved key `intervalMs` is data and stays |

Not renamed here: the provider's `previewIntervalMs`, `watchIntervalMs` and
`watchIntervalMinimumMs`, which change with the provider's facets.

## One palette for every panel, in any window (AC-1h, December 2026)

A panel takes the Theme's colours whatever window it stands in. Until now the panels'
palettes were written out nine times and the panels looked right only where the window
carried the palette (`TelemetryWindow`); in a plain `ApplicationWindow` they took the
desktop's.

- A host no longer sets any `palette.*` line on its window or on a panel to make the panels
  look right: `EndpointPanel`, `ServicePanel`, `CommandPanel`, `FieldEditor`,
  `EndpointTreePanel`, `WatchlistPanel` and `BatchPanel` now derive from
  the new `ThemedPane`, which writes the Theme's roles once (the colours of the window's
  own controls beside the panels are still `TelemetryWindow`'s, or the host's).
- A role a host sets on a panel instance still wins, and a role a host changes on the
  `Theme` singleton still reaches every panel. (A palette held once in the singleton and
  assigned to a panel was tried and declined: Qt copies it on assignment, so it neither
  follows a later change of a role nor keeps a role set on the instance.)
- `Configurator` takes the Theme's roles. Three colours change slightly in a program that
  used it with no palette of its own: the alternate row `#1c2836` becomes `#151d27`
  (`Theme.surfaceAlternate`), the button `#233349` becomes `#2a3c52` (`Theme.buttonFill`),
  the placeholder `#718297` becomes `#8c9fb3` (`Theme.textMuted`). Its status line takes
  `Theme.success` (`#83e1ce`, unchanged) when connected, and `Theme.textSecondary`
  (`#9fb0c3`) in place of the literal `#99abbf` when not.
- `Configurator` stays a `Control` and writes the same roles itself: as a `Pane` its layout
  changed (`tests/qml_layout` check 57 failed), so it is the one panel that does not derive from
  `ThemedPane`.
- `EndpointTreePanel` stands on `Theme.surfaceWindow`: it sets `ThemedPane.baseFill` for that.
  A role a panel instance sets still wins, as before.

## The live Plot does what the old Trend did; the Trend goes (AC-1h, December 2026)

`TrendPanel` and `TrendHistory` drew one watched Field, 512 points, in a canvas. The live
`TracePlot` draws every watched value with the same abilities and more (the equivalence,
ability by ability, is in the pull request), and the one thing the Trend had that the Plot had
no control for, its Clear, is now the Plot's graph menu item **Clear readings**. The history
plots of a recording (`TelemetryHistory`, `TelemetryHistoryPlot`) are unchanged.

| Removed | Use instead |
| --- | --- |
| `TrendPanel`, `TrendHistory` | `TracePlot { traces: dev.provider.watchTraces; provider: dev.provider }` (or `TelemetryPlot` for curves declared in QML). Pick a value from the Watchlist row's menu (Plot), Ctrl+P, a drop or "+ Value"; booleans and enums are drawn in lanes, gaps are not connected. |
| `TrendHistory.clear()`, the panel's Clear | The graph menu's **Clear readings** (`WatchTraces.clearReadings(paths)`): empties the readings of the curves shown, which stay plotted. |
| `TelemetrySession.trendHistory` | Nothing: the Plot reads `dev.provider.watchTraces`. |
| `WatchlistModel` roles `sampleRevision`, `sampleEpoch`, `sampleText`, `statusCode` | Nothing: only the Trend read them. `status` is the row's status; `sampleValue` and `sampleExact` stay. |
| `WatchStatus`, `watchStatusCode()` of `Telemetry/UX/WatchSample.hpp` | Nothing: nothing but the `statusCode` role used them. |

A host that still names `TrendPanel` fails when its QML loads (an unknown type); one that sets
`history:` or reads `trendHistory` fails when that line runs. The Trend drew this computer's
time as milliseconds since it started and kept 512 points; the Plot draws the time of day and
keeps ten minutes. For the one Field the Trend showed:

```qml
TelemetrySession { id: dev; host: "127.0.0.1"; port: 5577; autoConnect: true }
WatchlistPanel { provider: dev.provider }
// was: TrendPanel { provider: dev.provider; history: dev.trendHistory }
TracePlot { traces: dev.provider.watchTraces; provider: dev.provider }
```

## One way to open a transport (UX side of SDK-5, December 2026)

The SDK opens every transport the same way: `setTarget(...)`, then `open(Opening)`, where an
`Opening` is `Opening::descriptorOnly()` or `Opening::encoded(session)` and cannot be made from
an integer. The `connectTo` family and `setReadManyDiscovery` are gone from the SDK. Needs the
SDK of the paired pull request (`One way to open a transport`).

| Removed | Use instead |
| --- | --- |
| `TcpTransport::connectTo(host, port)` (`tests/inspector_tcp`) | `setTarget(host, port)`, `open(Opening::descriptorOnly())` |
| `SerialTransport::connectToWithEncoded(name, baud, session)` (`InspectorController::connectSerial`) | `setTarget(name, baud)`, `open(Opening::encoded(session))` |
| `SerialTransport::setReadManyDiscovery(bool)`, `InspectorController::readManyDiscovery` and `setReadManyDiscovery` | The transport admits a device with or without `read-many.bin`. `InspectorController::requireReadMany` (and `setRequireReadMany`) is the Inspector's own policy: after the Descriptor is read, a device that lists no ReadMany closes the connection with the status "ReadMany is required, but this device lists no /telemetry/read-many.bin." The checkbox is `requireReadManyCheck`: "Require ReadMany on the next UART connection". |

A device on the serial link whose files are listed but whose descriptor cannot be used (no
`descriptor.bin`, refused, wrong size) used to wait for ever in the Inspector once the SDK's serial
transport kept such a device open for its files. The Inspector shows telemetry only, so it now ends
that connection on `filesOnlyReached()` and says why in the status, in the words the TCP side uses.
A host that opens an SDK transport itself changes the same way as above.

## The Device tree takes typed contracts, its model's contract written down (UX-4b, December 2026)

The second of the typed panel contracts (the first, UX-4a, is above): the Device tree's source,
its values, its drops and a value's declarations. Four `Telemetry.UX` types, not creatable from
QML, installed as `<Telemetry/UX/DeviceTree.hpp>`, `TreePreviews.hpp`, `TreeDrops.hpp` and
`ValueDeclarations.hpp`; `PanelProvider` gains `tree`, `drops` and `declarations`, and
`DynamicConfiguratorProvider` provides all three (the previews as `tree.previews`).

- **`DeviceTree`**: `endpoints` (a `QAbstractItemModel*`), `selectedEndpointIndex`, `previews`,
  `selectEndpoint(index)`, `revealGroup(path)`, `revealGroupRequested(path)`, and what the tree
  asks of the model beyond a plain `QAbstractItemModel`: `pathOf(index)`, `isGroup(index)`,
  `indexOfPath(names)`, `indexOfGroupPath(path)`, `endpoint(index)`, `requestHex(index)`,
  `widestFieldType`, `widestShortFieldType`, `fieldTotal`, `commandTotal`, `serviceTotal`,
  `deepestGroup`, `fingerprint`. Only `endpoints` is pure virtual; every other member has a
  default computed from the model's roles, so a plain model needs no subclass of its own.
  **The model's contract is written down** in `DeviceTree.hpp` and the module README: required
  roles `name`, `detail`, `isEndpoint`; every other role optional with a stated default.
  *The choice made:* those members are on the facet and take an index, not on the model, so a
  backend keeps a plain `QStandardItemModel`, a proxy or a `ListModel`.
- **`TreePreviews`**: `supported`, `interval`, `readNow()`, `setDemand(view, indexes)`,
  `clearDemand(view)`. **`TreeDrops`**: `plan(items, target)`, `drop(items, target)`.
  **`ValueDeclarations`**: `properties(path)`.
- **`EndpointTreePanel`** has typed properties `tree`, `drops`, `declarations` and `modbusMap`,
  each defaulting from `provider`; `provider` is now optional (it was `required`). Without a
  `tree` the panel shows the empty tree. Its `typeof` probes for these members are gone: a
  facet that is not offered is null. Every `objectName` and behaviour stays. The panel's
  `pathOf(index)` helper is now `rowPath(index)`, which asks `tree.pathOf`.
- Delegate roles stay optional (the `typeof model.X` reads stay): the contract says each role is
  optional, and a `required property` would fail a model that has no such role.
- **The provider's QML members that the facets carry are gone**; their C++ methods stay.

| Was (QML) | Now |
| --- | --- |
| `provider.endpoints` | `provider.tree.endpoints` |
| `provider.selectedEndpointIndex` | `provider.tree.selectedEndpointIndex` |
| `provider.selectEndpoint(index)` | `provider.tree.selectEndpoint(index)` |
| `provider.revealGroup(path)`, signal `revealGroupRequested` | `provider.tree.revealGroup(path)`, `provider.tree.revealGroupRequested` |
| `provider.previewsSupported` | `provider.tree.previews.supported` (`tree.previews` null: none) |
| `provider.previewIntervalMs` | `provider.tree.previews.interval` |
| `provider.readPreviewsNow()` | `provider.tree.previews.readNow()` |
| `provider.setPreviewDemand(view, indexes)`, `clearPreviewDemand(view)` | `provider.tree.previews.setDemand(...)`, `.clearDemand(view)` |
| `provider.valueProperties(path)` | `provider.declarations.properties(path)` |
| model's `widestFieldType`, `deepestGroup`, `fieldTotal`, ..., `pathOf`, `isGroup`, `indexOfPath`, `endpoint`, `requestHex`, `fingerprint` as read by the panel | the same names on `tree` |

- Kept for now: `provider.dropPlan` and `provider.dropOn` stay QML members beside the `drops`
  facet - the Watchlist, the Batch and the Plot panels call them until they take the facet
  (UX-4d, 4e). `EndpointTreePanel` and `EndpointPanel` use `drops`/`tree`.
- `EndpointPanel` reveals a breadcrumb's group through `provider.tree` and reads a value's
  properties from `provider.declarations`; the Watchlist reads them from
  `provider.declarations` too. A provider (a fake) without these shows no reveal and no
  Properties.
- A host with its own provider that is no `PanelProvider` (a `QtObject`) hands the panel
  `tree: ...` and keeps `provider: ...` for the Watchlist and Batch members.

## The Details panel takes typed contracts (UX-4c, December 2026)

The third of the typed panel contracts (UX-4a and UX-4b are above): the selected endpoint as Details
shows it, and what it can do. Three `Telemetry.UX` types, not creatable from QML, installed as
`<Telemetry/UX/EndpointDetails.hpp>`, `FieldActions.hpp` and `CallActions.hpp`; `PanelProvider` gains
`details`, `DynamicConfiguratorProvider` provides it, and `BatchItemDetails` now derives from
`EndpointDetails`.

- **`EndpointDetails`**: `selection`, `values`, `responses`, `commandSelected`, `serviceSelected` (pure),
  `selectionInfo`, `definitions`, `definitionRootIndex`, `serviceResponseEndpoint`, `editing`,
  `canEdit`, `status`, `valueNote`, `switchable`, the sub-facets `fieldActions` and `calls` (null: not
  offered), `setScalarText(index, text)`, `closeValue()`, `setOperation(op)`,
  `defaultsUnder(row)`, `resetDefaultsUnder(row)`, `path(row)`, `replyProperties(row)` and the signal
  `readFinished(published)`. **`FieldActions`**: `canRefresh`, `refresh()` (pure), `canApply`, `apply()`,
  `beginEdit()`, `cancelEdit()`, `selectionRequiresDiscard`, `outcomeText`, `outcomeNeedsAttention`,
  `applyFinished(confirmed)`. **`CallActions`**: `canExecute`, `executeCommand()`, `canCallService`,
  `callService()` (all pure), `commandOutcomeText`, `serviceOutcomeText`, `commandOutcomeNeedsAttention`,
  `serviceOutcomeNeedsAttention`, `commandFinished`, `serviceFinished`.
- **The models' contract is written down** in `EndpointDetails.hpp` and the module README, as 4b did for the
  tree: required roles of the value delegate (`name`, `detail`, `value`, `isAggregate`, `childCount`,
  `loadedCount`, and `editable`, `editorText` for `values`), of `definitions` (`name`, `detail`,
  `isEndpoint`), every optional role with its default, and the optional methods the panel asks of the
  tables (`contentRoot()`, `sectioned()`, `isGrid(index)`, `pathOf(index)`, `indexOfPath(path)`,
  `limitsRefusal`, `limitsStepped`, `shape`, `deepest`, `stale`, `staleNote`, `refreshing()`).
- **`EndpointPanel`** (so `FieldEditor`, `CommandPanel`, `ServicePanel`) has typed properties `details`,
  `tree`, `modbusMap`, `declarations`, each defaulting from `provider`; `provider` is now optional (it
  was `required`), `fieldActions` and `calls` are read from `details`. `Configurator` has `details`,
  `tree`, `modbusMap` and `declarations` and hands them on; its `provider` is optional too. The `typeof`
  probes for these members are gone: a sub-facet that is not offered is null. Every `objectName` and word
  stays. **With no `fieldActions` the panel shows no Read, Cancel or Apply, and with no `calls` no
  Execute or Call** (before, a provider without `canRefresh` showed a disabled Read); `FieldActions`
  that is there but has `canRefresh` false still shows Read disabled.
- **`BatchPanel`** hands its item pane `details: item` (it was `provider: item`), the one line of
  `BatchPanel` that changed; the Batch's own members are still read from `provider`.

## The Watchlist takes typed contracts; a poller of one's own can fill it (UX-4d, December 2026)

The third of the typed panel contracts (UX-4a and UX-4b are above): the Watchlist's source and
its three optional abilities. Four `Telemetry.UX` types, not creatable from QML, installed as
`<Telemetry/UX/WatchValues.hpp>`, `WatchFormats.hpp`, `WatchLimits.hpp` and `WatchSets.hpp`;
`PanelProvider` gains `watch`, and `DynamicConfiguratorProvider` provides it (the abilities as
`watch.formats`, `watch.limits`, `watch.sets`). `PathCompletion.hpp` is installed too: the
facet implements `PathCompletionSource` (with "nothing listed"), so the "+ Add a path" row works
on a facet alone.

- **`WatchValues`** is one `PanelFacet` with a minimum of `rows` (any `QAbstractItemModel`),
  `active`, `interval`/`setInterval()`, `start()` and `stop()`; everything else has a default
  meaning "not offered" (writing a row, the "+" row, the tree's boxes, ...). `shown` defaults to a
  `WatchRows` over `rows`. **The model's contract is written down** in `WatchValues.hpp` and
  the module README: required roles `name`, `status`, `text`; every other role optional with a
  stated default; the members of `shown` the panel calls.
- **`WatchlistPanel`** has typed properties `watch`, `drops` and `declarations`, and
  `WatchAddRow` has `watch`, each defaulting from `provider`; `provider` is now optional (it was
  `required` on the Watchlist). Without a `watch` the panel is an empty Watchlist. Its `typeof`
  probes for these members are gone; a facet that is not offered is null (`watch.formats` null:
  no format control, and so on). The Batch ("Add to Batch", a parameter set's Batch step) and the
  Plot ("Plot", the Min/Max/Mean columns) are still read from `provider` until their facets
  arrive (UX-4e). `EndpointTreePanel` has `watch` too, for its boxes. Every `objectName`, word and
  behaviour stays.
- **A write's outcome is an `Outcome`.** `watch.writeOutcome` is a `Telemetry.Outcome`,
  `watch.writing` says it is on its way, `writeOutcomeText` and `writeOutcomeAt` are the words and
  the time (rule R2). The provider's word becomes: `confirmed` `Done`; `differs` `Differs`;
  `unconfirmed` `Unknown`; `refused` `Refused`; `writing` and "" `None` with `writing`. `Outcome`
  gains `Differs`, appended (the same line as the names PR, UX-names).
- **`watch.interval`/`intervalMinimum`** are `watchIntervalMs`/`watchIntervalMinimumMs` (rule R3).
- **Two members the design did not name**, because a default that refuses cannot say "not
  offered": `canAddPaths` (the "+" row is shown) and `treeBoxes` (the Device tree shows boxes
  and not "Add N" marks, and the Watchlist's empty state says "Tick Fields" and not "Select a
  Field").
- **The provider's QML members that the facets carry are gone**; their C++ methods stay.

| Was (QML) | Now |
| --- | --- |
| `provider.selection`, `values`, `responses`, `commandSelected`, `serviceSelected`, `selectionInfo`, `definitions`, `definitionRootIndex`, `serviceResponseEndpoint`, `editing`, `canEdit` | the same names on `provider.details` |
| `provider.detailsStatus` | `provider.details.status` |
| `provider.setScalarText(index, text)`, `defaultsUnder(row)`, `resetDefaultsUnder(row)`, `replyProperties(row)` | the same names on `provider.details` |
| `provider.detailsPath(row)` | `provider.details.path(row)` |
| `provider.canRefresh`, `canApply`, `selectionRequiresDiscard`, `refresh()`, `apply()`, `beginEdit()`, `cancelEdit()` | the same names on `provider.details.fieldActions` |
| `provider.writeOutcome`, `writeOutcomeNeedsAttention` | `provider.details.fieldActions.outcomeText`, `.outcomeNeedsAttention` |
| `provider.canExecute`, `canCallService`, `executeCommand()`, `callService()` | the same names on `provider.details.calls` |
| `provider.commandOutcome`, `serviceOutcome` | `provider.details.calls.commandOutcomeText`, `.serviceOutcomeText` |
| `provider.commandOutcomeNeedsAttention`, `serviceOutcomeNeedsAttention` | the same names on `provider.details.calls` |
| `BatchItemDetails.detailsStatus` | `.status` |
| `BatchItemDetails.stateChanged()` | `.changed()` (also `PanelFacet.connected`, `busy`, `allowMutations` are now its base members) |

- Kept: `provider.connected`, `busy`, `allowMutations`, `statusText` and the Watchlist, Batch and Plot
  members stay on the provider until their facets arrive (UX-4d, 4e).
- A host with its own provider that is no `PanelProvider` (a `QtObject`) may give it a `details`
  property that holds an `EndpointDetails`, or hand the panel `details: ...` itself. A QML `QtObject`
  cannot stand in for the facet: a typed property takes a C++ object.
- Response rows' Properties: offered only where `details.replyProperties(row).declared` is true (the
  default answers `{declared: false}`; `BatchItemDetails` keeps it), so the Batch item's pane offers none,
  as before. A provider-backed response row that declares nothing loses its "declares nothing" item.
- With no `fieldActions` the panel shows no Read, Cancel or Apply, and with no `calls` no Execute or Call
  (before, they were shown disabled).

| `provider.watchlist` | `provider.watch.rows` (`watchlist` stays for the Trend) |
| `provider.watchRows` | `provider.watch.shown` |
| `provider.watchActive`, `watchPending`, `watchStatus`, `watchPace`, `watchReadable`, `watchLimit`, `watchRevision` | `provider.watch.active`, `.pending`, `.status`, `.pace`, `.readable`, `.limit`, `.revision` |
| `provider.watchIntervalMs`, `watchIntervalMinimumMs` | `provider.watch.interval`, `.intervalMinimum` |
| `provider.watchIndividual`, `watchReadManySupported`, `watchRequiresExplicitIndividual`, `watchPushAllowed`, `watchPushOffered`, `watchChangesWhilePolling` | the same words without `watch`, on `provider.watch` (`.individual`, `.readManySupported`, ...) |
| `provider.startWatch()`, `stopWatch()`, `refreshWatch()`, `clearWatch()` | `provider.watch.start()`, `.stop()`, `.refresh()`, `.clear()` |
| `provider.canAddWatch`, `addWatch()` | `provider.watch.canAdd`, `.addSelection()` |
| `provider.checkWatchPath(text)`, `addWatchPaths(lines)` | `provider.watch.checkPath(text)`, `.addPaths(lines)` (`addWatchPaths` stays a QML member: the Plot's panel calls it) |
| `provider.removeWatch(row)`, `removeWatchRows(rows)` | `provider.watch.removeRows(rows)` |
| `provider.watchRowOf(path)` | `provider.watch.rowOf(path)` (`watchPaths` stays QML: the Plot) |
| `provider.canWriteWatch`, `watchWriting`, `writeWatch(row, text)`, `holdWatchText`, `dropWatchHeld` | `provider.watch.canWrite`, `.writing`, `.write(row, text)`, `.hold(row, text, reason)`, `.dropHeld(row)` |
| `provider.watchWriteKind` (string), `watchWriteOutcome`, `watchWriteAt` | `provider.watch.writeOutcome` (an `Outcome`), `.writeOutcomeText`, `.writeOutcomeAt`; signal `watchWriteFinished` is `watch.writeFinished` |
| `provider.watchEditPreview`, `watchEditStep`, `watchRangeRefusal` | `provider.watch.editPreview`, `.editStep`, `.rangeRefusal` |
| `provider.watchFormat`, `chooseWatchFormat`, `setWatchRowFormat`, `resetWatchFormats`, `watchFormatsDiffer`, `watchOwnFormatCount` | `provider.watch.formats.format`, `.choose`, `.setRowFormat`, `.reset`, `.differ()`, `.ownCount` |
| `provider.watchLimits`, `watchRangeBeyond`, `setWatchLimits`, `watchDefaultLines` | `provider.watch.limits.limits`, `.rangeBeyond`, `.setLimits`, `.defaultLines` |
| `provider.watchSet`, `watchSetName`, `saveWatchSet`, `loadWatchSet`, `clearWatchSet`, `watchSetEntry`, `watchSetMissing` | `provider.watch.sets.set`, `.name`, `.save`, `.load`, `.clear`, `.entry`, `.missing` |
| `provider.watchState`, `watchRefusal`, `watchTally`, `watchCandidate`, `setWatchMany`, `addWatchMany` | `provider.watch.treeState`, `.treeRefusal`, `.treeTally`, `.treeCandidate`, `.setTreeWatched`, `.addTreeRows` |

- Kept for now as QML members, because the Plot's and the Trend's panels still read them (UX-4e,
  UX-4f): `watchlist`, `watchCount`, `watchPaths`, `addWatchPaths`, `watchTraces`, `dropPlan`,
  `dropOn`, and the host API (`watchBindings`, `addWatchBindings`, `restoreWatchBindings`,
  `watchRowFormats`, `setWatchRowFormats`, `restoreWatchLimits`).
- The Watchlist row roles the panel reads for a write are `writeOutcome` (an `Outcome` number) and `writing` (a bool), as the names PR made them.
- A host with its own provider that is no `PanelProvider` (a `QtObject`) hands the panel
  `watch: ...` and keeps `provider: ...` for the Batch and the Plot.
- A `rows` model of a backend with no `watchRows` is now shown as a list or a tree, and its rows can
  be selected: `shown` always exists (the facet makes a `WatchRows` over `rows`).

## Panels read only their contracts; the provider's QML names they replaced are gone (UX-4f, December 2026)

The last of the typed panel contracts (UX-4a to UX-4e are above). No new members and no
behaviour change: every `objectName`, word and behaviour stays. What the panels still read from
`provider` by name moved to the facets, and per the design's Q6 **the provider's QML markers
(`Q_PROPERTY`, `Q_INVOKABLE`) of every member a facet carries are gone; the C++ methods stay**, so
a C++ caller (`provider->batchCount()`, `provider->watchTraces()`) is unchanged. A QML name that
is gone fails when its line runs, not when the host builds: search the host for each old name.

- **Panel properties.** `EndpointTreePanel` and `WatchlistPanel` have a typed `batch` (a
  `BatchList`), `WatchlistPanel` a typed `plot` (a `PlotFeed`) and `TracePlot` a typed `watch` (a
  `WatchValues`), each defaulting from `provider` like the others; a host without a provider sets
  them. `Configurator` shows its Watchlist and Batch where `provider.watch.rows` and
  `provider.batch.items` exist.
- **`BatchAddRow.facet` is the `batch`** (a `PathAddRow`'s `facet`, which says whether changes are allowed and what moved, was the
  provider; the "Allow changes" link of the "+" row reads `batch.allowMutations`).
- **`BatchList.item` is an `EndpointDetails*`** (it was `QObject*` until UX-4c made the type). A
  backend that overrides `item()` returns an `EndpointDetails`; `BatchItemDetails` is one.

| Was (QML) | Now |
| --- | --- |
| `provider.batchItems`, `batchSupported`, `batchPending` | `provider.batch.items`, `.supported`, `.pending` |
| `provider.addBatchPaths(lines)`, `removeBatchItems(uids, words)` | `provider.batch.addPaths(lines)`, `.removeItems(uids, words)` |
| `provider.executeBatchFrom(row)`, `canExecuteBatchFrom(row)`, `batchRepeatWords(row)` | `provider.batch.executeFrom(row)`, `.canExecuteFrom(row)`, `.repeatWords(row)` (no panel read these by name; 4e moved them) |
| `provider.watchTraces` | `provider.plot.traces` |
| `provider.watchlist` | `provider.watch.rows` |
| `provider.watchCount`, `watchPaths()`, `addWatchPaths(lines)` | `provider.watch.count`, `.paths()`, `.addPaths(lines)` |
| `provider.dropPlan(items, target)`, `dropOn(items, target)` | `provider.drops.plan(items, target)`, `.drop(items, target)` |
| `provider.connected`, `busy`, `allowMutations` | the same names on any facet, e.g. `provider.details.connected`; `allowMutations` is writable there (`provider.details.allowMutations = x`) |
| `TracePlot { traces: x.watchTraces; provider: x }` | `TracePlot { provider: x }` (or `traces: x.plot.traces`) |

Every member of the provider and what happened to it:

| Member | Was | Now |
| --- | --- | --- |
| `batchItems`, `batchSupported`, `batchPending` | `Q_PROPERTY` | marker gone; `batch.items`, `.supported`, `.pending` |
| `addBatchPaths`, `removeBatchItems` | `Q_INVOKABLE` | marker gone; `batch.addPaths`, `.removeItems` |
| `executeBatchFrom`, `canExecuteBatchFrom`, `batchRepeatWords` | `Q_INVOKABLE` | marker gone; `batch.executeFrom`, `.canExecuteFrom`, `.repeatWords` |
| `watchTraces` | `Q_PROPERTY` | marker gone; `plot.traces` |
| `watchlist`, `watchCount` | `Q_PROPERTY` | marker gone; `watch.rows`, `watch.count` |
| `watchPaths`, `addWatchPaths` | `Q_INVOKABLE` | marker gone; `watch.paths()`, `watch.addPaths()` |
| `dropPlan`, `dropOn` | `Q_INVOKABLE` | marker gone; `drops.plan()`, `drops.drop()` |
| `connected`, `busy`, `allowMutations` | `Q_PROPERTY` | marker gone; `PanelFacet`'s, on every facet |
| `history` | `Q_PROPERTY`, writable | **kept**: a host sets it (`setHistory`, design 3.6); a facet's `history` only reads |
| `statusText` | `Q_PROPERTY` | **kept**: no facet carries it (the design's `PanelProvider::statusText` is not built; adding it is a new member) |
| `deviceName`, `presentationProblem`, `setPresentation` | `Q_PROPERTY`, `Q_INVOKABLE` | **kept**: the host's API (design 3.6) |
| `watchBindings`, `addWatchBindings`, `restoreWatchBindings`, `watchRowFormats`, `setWatchRowFormats`, `restoreWatchLimits` | `Q_INVOKABLE` | **kept**: the project persistence of the host's API (design 3.6) |

The examples (`dynamic_qml`, `qml_session`, `qt_connection`, `qt_docking`) moved to the new names.

### What a client changes (read-only list)

`telemetry-qt-client` (read at 2af155b, nothing changed there) reads the gone names below; it moves
when the client moves to this UX. Not listed: reads that UX-4d already removed
(`device.watchActive`, `watchIndividual`, ...), which that section's table covers.

| File:line | Old | New |
| --- | --- | --- |
| `app/qml/Main.qml:39`, `:1054`, `:1056`, `:1186`, `:1187` | `device.watchTraces` | `device.plot.traces` |
| `app/qml/ExtraPlotDock.qml:19`, `:26`, `:31` | `device.watchTraces` | `device.plot.traces` |
| `app/qml/PlotDock.qml:16`, `:26` | `device.watchTraces` | `device.plot.traces` |
| `app/qml/TrendContent.qml:14` | `device.watchTraces` | `device.plot.traces` |
| `app/qml/Main.qml:220` | `device.watchCount` | `device.watch.count` |
| `app/qml/WatchDock.qml:47` | `device.watchCount` | `device.watch.count` |
| `app/qml/PollingChip.qml:31`-`:34` | `chip.provider.watchCount` | `chip.provider.watch.count` |
| `app/qml/StatusBar.qml:77`, `:80`, `:81`, `:84`, `:85`, `:86` | `bar.provider.watchCount` | `bar.provider.watch.count` |
| `app/qml/WorkspaceActions.qml:84` | `provider.watchCount` | `provider.watch.count` |
| `app/qml/WorkspaceActions.qml:196`, `:203` | `commands.provider.watchCount` | `commands.provider.watch.count` |
| `app/qml/Main.qml:259`, `:260`, `:262` | `device.allowMutations` | `device.details.allowMutations` |
| `app/qml/AppMenuBar.qml:371` | `bar.provider.allowMutations` | `bar.provider.details.allowMutations` |
| `app/qml/WorkspaceActions.qml:306`, `:309`, `:310` | `commands.provider.allowMutations` | `commands.provider.details.allowMutations` |
| `app/qml/WriteToDevice.qml:98` | `provider.allowMutations` | `provider.details.allowMutations` |
| `app/qml/Main.qml:949`, `:955`, `:1074`, `:1089`, `:1292`, `:1297` | `device.busy` | `device.details.busy` |
| `app/qml/WorkspaceActions.qml:307` | `commands.provider.busy` | `commands.provider.details.busy` |
| `tests/*.cpp` (C++ calls on the provider: `batchCount()`, `addBatchPaths`, `watchTraces()`, `dropPlan`, ...) | unchanged | unchanged: the C++ methods stay (Q6) |

## The pair moves to SDK 751a23e (December 2026)

`.github/release-pair.json`, the four `SDK_EXPECTED_REVISION` defaults of `ci.yml` and the 15-minute page
now name SDK `751a23e5fc2548d46386648bddb673ba72017b3b` (was `f9d7cc0bc189bfcd98a1399dd703e2cb2636c07a`).
The SDK's changes between the two were read for what this library meets:

| SDK change | What UX meets |
| --- | --- |
| #136: 49 CMake components regrouped into 38, the old names stay as the same targets | The dynamic configurator asks for `wire` instead of `modbus_wire`; the SDK lists in CI, the examples and the packaging script still use the old names, which the SDK accepts |
| e05cdcc: `lastRefusal()` dropped | Not used here |
| `Endpoint::read` takes a `QString* problem`, `Field::write` and `call` explain a refusal; a read is no longer refused while a change is out | Source compatible (the argument defaults to null); no UX call site changes |
| `cancelUnsent`, the files client's cancel leaves a handed-off request alone | Source compatible; `DeviceFileTransfers` keeps calling the files reader's and writer's `cancel()` |
| A connection closed with a request on the wire needs the same peer to finish its recovery and refuses another address ("Reconnect the previous peer to finish session recovery"); with a watch running that is now the usual case | No library change; `tests/qml_session` stops the watch and lets the line go quiet before the close that is followed by another address (it failed 2 runs in 3 without it) |
| 6f8826a, 6c787e5: exchange time limits follow the request's own `timeoutMs` | No UX code sets a transport time limit |

Built against the SDK installed at that revision with `-Wall -Wextra -Werror`; `tests/qt_connection` and
`tests/packages` pass unchanged.

## A deliberate close leaves the line quiet first (December 2026)

`TelemetrySession::close()` with a request on the wire used to disconnect at once, and the SDK retires such a
session as recoverable: `recoveryRequired()` turned true and any other address was refused ("Reconnect the
previous peer to finish session recovery"). With a watch running that was the usual case. Now a close that finds
the session busy stops the session's reading, waits for what is on the wire to be answered (`progressed`,
`admissionChanged`, `stateChanged`), and then disconnects; it disconnects anyway after 10 s (the SDK's exchange
time limit; a request's own limit is 30 s and the transport waits 250 ms more), and recovery then applies as
before. A close with nothing on the wire, a link that drops on its own, and destruction are unchanged and
immediate. While a close waits, `connected()` stays true and `open()` is refused with `problem()` saying the
connection is closing (it does not queue); the refusal clears when the close ends.

| Added (library header `Telemetry/UX/WatchSource.hpp`) | Why |
| --- | --- |
| `holdReads(ConnectionSession*, bool)` and `readsHeld(const ConnectionSession*)` | The one switch every poller consults: the sources of `watchSource()` (the Watchlist, the Plot's reads, `ValueReader`, the Reading host), the Batch and the endpoint previews report busy while it is held, and `ArrayReader` asks for nothing. `TelemetrySession` is the only caller; it keeps the hold on the session as a dynamic property, so it goes with the session |

No call site changes. `tests/qml_session` closes plainly again, with a watch running, before every other address,
and holds two checks of its own: a close with a poll on the wire repeated twelve times against two devices, and a
close whose request never answers (a relay that stops the answers) that ends at its bound with recovery required.

### One quiet close for every owner of a session

The close above is no longer written inside `TelemetrySession`: it is `QuietClose`
(`<Telemetry/UX/QuietClose.hpp>`, the reading layer), so a program that owns a `ConnectionSession` itself and
has a Disconnect button closes the same way. `TelemetrySession` uses one; its behaviour is unchanged.

| Added | What it is |
| --- | --- |
| `QuietClose(ConnectionSession*, QObject* parent = nullptr)` | One per session, made by its owner and destroyed before it |
| `close(int boundMs = 10000)` | Disconnects now when nothing is on the wire; else holds the reads, waits for quiet through `progressed`, `admissionChanged` and `stateChanged`, disconnects at quiet or at the bound, then lets the hold go. A second call while closing does nothing |
| `closing()`, signal `closingChanged()` | For the button and the status to say so; `false` is emitted before the disconnect it ends with |

A host that called `session.disconnect()` for the operator's Disconnect calls `quietClose.close()` instead. A link
that drops on its own, and destroying the session, stay immediate (do not use `QuietClose` for them).

## UX 1.0.0 and the pair moves to SDK 1.0.0 (December 2026)

The library's version is `1.0.0` (was `0.1.0`), and its CMake package `TelemetryUX` is versioned with
`SameMajorVersion` (was `SameMinorVersion`): a consumer that asks for `find_package(TelemetryUX 1.0.0 ...)`
is served by any `1.x` that is not older. The npm package `telemetry-ux` is `1.0.0` and depends on
`telemetry-sdk` `^1.0.0`.

The policy from here: `1.0.x` fixes without breaking the API; `1.1.0` and later add compatible features;
`2.0.0` is the version for an incompatible change.

| Where | Before | Now |
| --- | --- | --- |
| `VERSION`, `package.json`, `lib/CMakeLists.txt` | `0.1.0` | `1.0.0` |
| `find_package(Telemetry ...)` and `find_package(TelemetryUX ...)` in tests, examples, docs | `0.1.0` | `1.0.0` |
| Package versions the tools and tests expect (`telemetry-sdk-1.0.0.tgz`, the SDK's `sdkVersion`) | `0.1.0` | `1.0.0` |
| `.github/release-pair.json`, the four `SDK_EXPECTED_REVISION` defaults of `ci.yml`, `release-pair.yml`, the 15-minute page | SDK `751a23e`, `0.1.0` | SDK `ca2004ee9a7a0dafc0e9c839b8be841b59f42a88`, `1.0.0` (the SDK's own 1.0.0, API frozen) |

The SDK at this revision reports descriptor wire version `[3, 1]` in its installed metadata (was `[3, 0]`); the
Inspector tests that read it expect that.

A consumer that pinned `0.1.0` changes the number in its `find_package` and takes the SDK at `1.0.0`; the
pair is taken together. This entry moves the version and the pin only: no API changes here. The sections
above stay as the record of the earlier versions, with their `0.1.0` labels.

## 1.0.0: the API frozen (December 2026)

From `1.0.0` the surface below is frozen with the SDK's `1.0.0` (the pair named in `.github/release-pair.json`).
The release pair's SDK is `d0722a1b7169032f9378dec0e4ac70716b60ca3a`: `ca2004e` of the entry above plus its documents-only follow-up (same version, same `api/listing.txt`).
The policy is the owner's: `1.0.x` fixes without breaking the API; `1.1.0` and later add compatible features;
`2.0.0` is the version for an incompatible change.

**What is frozen** (source compatibility; every library here is static, so no binary interface is held):

- The QML modules `Telemetry`, `Telemetry.Recording`, `Telemetry.Serial`, `Telemetry.UX` and `TelemetryDark`: their
  public types, and each type's properties, signals, methods and enums. In `Telemetry.UX` that is the facets
  (`PanelFacet` and the facets of the panels), the panels, `Theme` and `Type`; the root-level `property`, `signal` and
  `function` members of the public QML files are part of it.
- The C++ headers the package installs, `PanelProvider`, `WatchTraces` with `append(path, ...)`, and the CMake package
  `TelemetryUX` with its components and targets (`SameMajorVersion`).
- Of `DynamicConfiguratorProvider` only the host API that design section 3.6 of the client's `AC1H_API_DESIGN.md` names:
  `setBinding`, `deviceName`, `setHistory`, `setPresentation`/`presentationProblem`, the project persistence
  (`watchBindings`, `addWatchBindings`, `restoreWatchBindings`, `watchRowFormats`/`setWatchRowFormats`,
  `restoreWatchLimits`), the recording feed and the Log. The provider's other C++ methods are the concrete class's own
  and are not frozen by this entry.
- The npm package `telemetry-ux`, with its `web/*.d.ts` and the `exports` of `package.json`.

**Held by a listing.** `api/listing.txt` lists that surface line by line: the installed `.qmltypes` members of the five
modules (normalised), the `qmldir` type lines (so an internal mark is part of it), the root-level declarations of the
public QML files, `Telemetry.Serial` (from its header), `web/*.d.ts` and the installed header paths.
`tools/api_listing/check.py` regenerates it in the job "Installed Dynamic QML Configurator (Linux)". It fails when the
committed listing is stale, and on a pull request when a line was removed or changed, unless `VERSION`'s major rose and
`MIGRATION.md` changed in the same pull request. Additions pass. Removing or changing a listed line needs a major
version and an entry here.

**What the listing does not guard.** It catches only part of the incompatible interface changes: a change inside a C++
signature that it does not carry (a default argument, a narrowed template, a changed return value of the same type)
passes it. And it says nothing of behaviour: that a compatible interface still behaves compatibly is held by the
regression suites, which stay as important as before: `tests/qml_session`, `tests/qml_life`, `tests/qt_device`,
`tests/qt_connection`, `tests/device_files`, `tests/dynamic_qml_configurator`, `tests/qml_layout`,
`tests/qml_recording`, `tests/qml_package` (the installed package from a consumer's side) and `tests/packages` (every
configuration of the package), with the web and example suites.

**Internal types.** In `Telemetry.UX` the panels' implementation details are marked internal (`QT_QML_INTERNAL_TYPE`, the
installed `qmldir` says `internal`): only the module's own files may name them. Nothing was removed and no file moved;
the 28 are the rows, menus, popups and helpers the panels are made of, listed in `lib/qml/Telemetry/UX/README.md`. A
standalone component a program could use on its own, and everything a host or a test names, stays public.

`QmlElements.md` is frozen with the rest, and its check (`tests/qml_recording`) runs both ways: an undocumented member
fails, and so does a documented one that is gone.

## 1.0.0: an empty modbus.bin is no map, not an invalid one (December 2026)

A behaviour fix made before the 1.0.0 tag, so it is part of 1.0.0; the API is unchanged (`api/listing.txt` does not
move). The SDK's contract is that a device whose Modbus map is off lists `/telemetry/modbus.bin` with 0 bytes, and
that "an empty file is no map" (`DeviceFileConventions.md`, `ModbusMap.md`). The Viewer used to read the empty file
as a broken one and showed "Not a valid Modbus map file: the device publishes no Modbus map" in the warning colour.

| Where | Before | Now |
| --- | --- | --- |
| The Viewer, an empty `modbus.bin` | codec problem "Not a valid Modbus map file: ...", a warning, the file shown as Binary | the Modbus map view says "This device publishes no Modbus map" in the ordinary secondary text colour: a state, no problem, no table |
| A project's kept copy (`ModbusMapFile`) with an empty `modbus.bin` and no descriptor beside it | `unreadable`: "no descriptor is kept beside its modbus.bin" | `absent`, no problem, as with a descriptor |
| A malformed map (too short, wrong magic, a version this program does not read) | the warning "Not a valid Modbus map file: ..." | unchanged |

The device's own state (`modbusMapState`) and the Export dialog already treated an empty file as absent; nothing
changes there. `ModbusMapContent` (not a QML element) gains the read-only property `absent`.

## 1.0.0: a compact recording format, schema version 7 (December 2026)

A change of the recording file made before the 1.0.0 tag, so it is part of 1.0.0; the API is unchanged
(`api/listing.txt` does not move: no header, type or member is added or removed; `TelemetryUX::recording`'s
classes keep every signature). The owner's emulator project of 9 minutes took 424 MB for 2,098,866 samples in
137,809 batches: **about 211 bytes a sample**, of which the value is at most 8. A run's UUID was stored three times
a sample, a time that is the batch's was stored twice, and the primary key of a rowid table is a second B-tree.

**Old projects and old recordings are not supported.** There is no migration and no reader for the old format.
`PRAGMA user_version` is now `7` (was `6`; the application id stays `TLR1`). A file of version 1 to 6 is refused in
plain words and never read, converted or touched: `RecordingStore` fails with "`<name>` is in an older format and is
not converted. Move it away to record.", and `HistoryReader` answers with `HistoryResult::oldPaths` set and
`recordingOldPathsWords()` ("This recording is in an older format and is not read or converted. Record again to see
these values here."; the function and the field keep their names, their words no longer say only "group.name"). A
version this code does not know (8 and up) is refused as unsupported, as before.

| Where | Before (version 6) | Now (version 7) |
| --- | --- | --- |
| A run | `run TEXT`, the 36-character UUID, in every table | `run INTEGER`; the UUID once, in `runs.uuid` |
| `samples` | rowid table `(run, sequence, ordinal, session, field, mono_ns, status, value_status, raw)` + its primary key index + `sample_time(run, session, field, mono_ns, sequence)` | `WITHOUT ROWID` `(run, session, field, sequence, ordinal, status, value_status, raw)`, its key the table: no time, no index beside it |
| A sample's time | `samples.mono_ns`, equal to its batch's `end_ns` in every row | its batch's `batches.end_ns`, found by the sequence |
| `batches` | rowid table + primary key index | `WITHOUT ROWID` `(run, sequence)`; `batch_end` on `(run, session, end_ns)` is kept |
| Bytes on disk a sample, every table and index counted | 215 (the measured mixture of the owner's file: batches of 3, 32, 21, 22 and 1 samples), 216 (78-sample ticks), 270 (only batches of 3) | 36 (mixture), 37 (78-sample ticks), 54 (only batches of 3) |
| Writing 1.5 M samples (99,802 batches) at full speed | 41,500 samples/s, 363 microseconds a batch | 71,500 samples/s, 210 microseconds a batch; in real time at 256 batches/s the queue peaks at 25 frames of 128, as before (40) |

The reads, on one generated recording of 1.5 M samples (the mixture), medians in ms, before and after. The reader
reads a time range from `batch_end` and seeks the samples by key. A session with no gap event asks the samples
alone; with gap events it runs a second statement for them and merges the two by `(t, sequence, ordinal)`, so
one gap event no longer puts every page back on a `UNION ALL` that sorted everything left in range.

| Read | Before | Now |
| --- | --- | --- |
| Opening a file (Catalog, 100 series) | 0.8 | 1.1 (a value's first and last time are the earliest of its first eight readings and the latest of its last eight, so one reading out of order cannot make a file unreadable) |
| Trend, whole run, 1 curve (2 x 1,024 buckets) / 8 curves | 165 / 1,378 | 61 / 488 |
| Trend, a state's changes over the whole run | 249 | 59 |
| Zoomed, every reading of 10 % / 2 % of the run | 80 / 77 | 6.2 / 1.8 |
| Follow poll (the readings after the last one) | 0.79 | 0.66 |
| Next change of a state | 80 | 2.1 |
| Readout at a cursor (`AtOrBefore`) / Measure (`Nearest`) | 39 / 0.29 | 0.42 / 0.47 |
| Every row of one value, 15,001 rows (CSV, Copy values) | 119 | 63 |
| Latest 10 s window | 78 | 1.9 |
| Trend, whole run, 1 curve, **one gap event** in the session (what an ordinary Stop writes) | 147 | 67 |
| Trend, whole run, 1 curve, 49,900 gap events | 2,204 | 616 |
| Follow poll in a session with 49,900 gap events | 0.86 | 0.87 |

A value's first and last time come from the earliest/latest of its first/last **257** readings when one value is read (8 in
the Catalog): a read takes its sequence when it is sent and up to 256 pushes that waited behind it are numbered after
it with their own earlier times (`DynamicWatchlist::makeRoomWaiting()`). A reading further out of time order than
that may be left out of a range read; it is still in the file (`RecordedFrame` says so).

A recording is refused before SQLite opens it when its header says it is one of ours (`TLR1`) of version 1 to 6, or
above 7: the header is read (on Windows its first 100 bytes, elsewhere through SQLite, read-only and immutable, which
keeps the live writer's POSIX locks), so a refused WAL file gets no `-wal`/`-shm` beside it and nothing is
checkpointed into it; a file whose header says 0/0 with a non-empty `-wal` beside it (a writer that died before its
first checkpoint) is asked through a read-only connection. A file made by a newer version says so in its own words (`recordingNewerWords()`: "This recording
was made by a newer version of this program and is not read. Open it with that version."). A file without `batch_end`
is "incomplete" in the reader's words.

`tests/recording/SizeCheck.cpp` holds the size (at most 50 bytes a sample on the mixture and on the 78-sample
shape, the worst case printed) and the refusal of an older file; `ReaderCheck.cpp` holds the reader against a
reference on random recordings with gaps, the plans of the statements it runs and the refusals without a trace;
`recording_bench` repeats the table.

A program that kept recordings of version 6 loses them as readable files: record again. The format is the one
the Telemetry Client opens; its `RECORDING_STORAGE.md` and `HISTORY.md` change with this (see the pull request).

## 1.0.0: a hidden plot draws nothing (December 2026)

A performance fix made before the 1.0.0 tag; the API is unchanged (`api/listing.txt` does not move). A `TraceView`
behind another tab was painted at every size change, and its curves were stroked on the CPU: it asked
whether its GPU layer was *visible*, which Qt answers "no" for every child of a hidden item. In the client a Trend
with a recording behind the Plot's tab cost about 360 ms at each step of a separator.

| Where | Before | Now |
| --- | --- | --- |
| A `TraceView` that is not shown (a tab behind another, a closed panel) | painted at each new size, the curves on the CPU | paints nothing; its state and signals are kept as before, and it is painted once when it is shown |
| A `TraceView` that is shown | the curves on the GPU, or on the CPU with the software scene graph | unchanged |
