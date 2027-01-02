# Configurator view and provider contract

`Telemetry.UX 1.0` supplies `Configurator` and the independently embeddable
`FieldEditor`, `CommandPanel` and `ServicePanel`. All use one shared renderer.
It has no Telemetry SDK, transport, client, FIFO, Descriptor parser or snapshot
ownership. The host owns a non-null QObject provider and its models for the
entire view lifetime. The existing InspectorController is one dynamic provider. The optional

Internal types are not API: `DragImages` (the drag badge's private image folder) and `Listeners` (whether a host hears a panel's signal) are C++ ones that are registered like the rest and may change without notice, and so are the QML files marked internal (below).

## Where the files are

A directory per topic: `controls` (colours, type and the small shared pieces), `trees` (what every
tree here shares), `device_tree`, `details`, `watchlist`, `plot`, `files` (Device files and the
Viewer) and `undo`. The contracts and what every panel shares stay at the top.

A directory is where a file lies, not part of its name. The module is flat for a program:
`qrc:/qt/qml/Telemetry/UX/<name>.qml`, and `<Telemetry/UX/<name>.hpp>` from the installed package
and from the source tree alike, where a header of one line in the build directory includes the
real one. A header that is installed includes another by that public name, so that it can be moved;
`tests/packages` stops on a quoted include that would not be found.

## Public and internal QML types (frozen in 1.0.0)

The 43 public types of `Telemetry.UX` that 1.0.0 had are frozen with the rest of the API (see [MIGRATION.md](../../../../MIGRATION.md#100-the-api-frozen-december-2026)).
The internal ones are the implementation details of the panels: the installed `qmldir` says `internal`, so only this module's own files may name them,
and they may change without notice. Nothing was removed.

- **Panels:** `Configurator`, `FieldEditor`, `CommandPanel`, `ServicePanel`, `EndpointPanel`, `EndpointTreePanel`, `WatchlistPanel`, `BatchPanel`, `TracePlot`, `DeviceFilesPanel`, `DeviceTransfersPanel`, `FileViewer`.
- **The Viewer's views, each usable on its own:** `HexPane`, `TextPane`, `TablePane`, `JsonView`, `DescriptorView`, `ValuesView`, `CapabilityView`, `ModbusMapView`.
- **Dialogs, toolbars and lines:** `ModbusExportDialog`, `UnsavedChangesDialog`, `QuestionDialog` (takes no press for as long as a double click takes; new, and may still change), `FileEditTools`, `UndoButtons`, `UndoNotice`, `LogLine`, `IconToolButton`, `LinkButton`, `FoldTitle`, `ProgressLine`, `CodeLine` (new, and may still change).
- **Pieces any panel of a program can use:** `ThemedPane`, `PathLabel`, `TypeLabel`, `ErrorGlyph`, `Chevron`, `TreeChevron`, `ValueCell`, `ValuesRow`, `ChoiceField`, `FoldMemory`, `DragBadge`, `DropGhost`.
- **Styling:** the singletons `Theme` and `Type`.
- **Internal:** `ActionButton`, `BatchAddRow`, `BranchGuide`, `CallQuestion`, `ColumnHeader`, `DecodedTreeView`, `DefaultsBar`, `DescriptorRow`, `DescriptorStrip`, `DeviceFileAccessLetter`, `DeviceFileMenu`, `DeviceFileProperties`, `DeviceFileRow`, `EndpointFacts`, `EndpointInfoLines`, `EndpointNotice`, `EndpointStatus`, `EndpointTitleRow`, `EndpointTreeRow`, `FindBar`, `FormColumns`, `GridCells`, `HouseTree`, `InspectorTable`, `KindIcon`, `KindsMenuItem`, `PathAddRow`, `PathAddRowCandidate`, `PlainToolTip`, `PlotAddChip`, `RowCheckBox`, `RowMenu`, `RowMenuItem`, `RowMenuSeparator`, `SendAgainDialog`, `TreeGuides`, `TreeRowFill`, `ValueProperties`, `WatchAddRow`.

The rule the split follows: mark internal only the implementation details of the panels; a standalone universal component that a third-party application could use stays public; remove nothing; that no consumer uses a component today is no reason to make it internal.

```qml
import Telemetry.UX

Configurator {
    anchors.fill: parent
    provider: host.deviceProvider
}
```

`provider` is optional (UX-4b, UX-4c: each panel takes typed facets, see below; the provider only supplies their defaults). No `controller` context property or global
singleton is read. A host may place the view in its own page or tabs without
copying the view or editing generated files. Connection controls, discovery,
permission opt-in and device ownership remain host responsibilities.

Use a narrow panel in a host-owned tab without endpoint navigation:

```qml
FieldEditor {
    anchors.fill: parent
    provider: host.deviceProvider
    headerComponent: Component { Label { text: "Device configuration" } }
    footerComponent: Component { Label { text: "Application-owned help" } }
}
```

Import `QtQuick.Controls` for the example's `Label`. `CommandPanel` and
`ServicePanel` have the same `provider`, `headerComponent` and `footerComponent`
properties. The host selects an endpoint through its existing provider; mounting
a panel neither selects nor submits it. A panel hides its editor and actions
when the current selection belongs to another category. Several panels may
observe one provider, sharing its selection and busy state.

`Configurator` also accepts `headerComponent` and `footerComponent` for host
content around the complete view. Narrow panels display only their category's
operation history. `EndpointPanel` is the base of the three narrow panels (a host that wants one panel with all
three sections may use it, as the client does) and `PlainToolTip` is internal; applications should
use the four public components above.

The provider exposes notifying properties:

| Properties | Contract |
| --- | --- |
| `details.values`, `details.responses` | QAbstractItemModel objects owned by the host (`endpoints` is `tree.endpoints`; the tables' contract is `EndpointDetails.hpp`, below) |
| `watch.rows` | QAbstractListModel owned by the host |
| `details.selection`, `details.serviceResponseEndpoint` | QString display names |
| `tree.selectedEndpointIndex` | The current `QModelIndex` in `tree.endpoints`; invalid when none is selected. Enables selection highlighting in `EndpointTreePanel`. |
| `details.connected`, `details.busy`, `details.editing` | Connection/operation/draft state |
| `details.fieldActions.selectionRequiresDiscard` | Optional host guard for changed input, including invalid editor text. Supplied by both built-in providers; independent of `canApply`. |
| `details.canEdit`, `details.fieldActions.canApply`, `.canRefresh` | Host-authorized Field actions |
| `details.commandSelected`, `details.serviceSelected`, `details.calls.canExecute`, `.canCallService` | Operation selection and action gates |
| `watch.active`, `watch.pending`, `watch.canAdd`, `watch.count` | Watchlist state and gates |
| `watchStatus`, `details.fieldActions.outcomeText`, `details.calls.commandOutcomeText`, `.serviceOutcomeText`, `statusText` | Already-classified display text; the view does not infer execution certainty |
| `watchIndividual`, `watchIntervalMs` | Writable watch mode and polling interval (0 to 60000 ms; 0 reads continuously at low priority); the provider validates changes |
| `watchIntervalMinimumMs` | The smallest interval the provider accepts (0 here); the interval box starts there, at 1 for a provider that does not say |

| `values`, `responses` | QAbstractItemModel objects owned by the host (`endpoints` is `tree.endpoints`, below) |
| `watch.rows` | QAbstractListModel owned by the host (the Watchlist reads it, below) |
| `selection`, `serviceResponseEndpoint` | QString display names |
| `tree.selectedEndpointIndex` | The current `QModelIndex` in `tree.endpoints`; invalid when none is selected. Enables selection highlighting in `EndpointTreePanel`. |
| `details.connected`, `details.busy`, `editing` | Connection/operation/draft state |
| `selectionRequiresDiscard` | Optional host guard for changed input, including invalid editor text. Supplied by both built-in providers; independent of `canApply`. |
| `canEdit`, `canApply`, `canRefresh` | Host-authorized Field actions |
| `commandSelected`, `canExecute`, `serviceSelected`, `canCallService` | Operation selection and action gates |
| `watch.active`, `watch.pending`, `watch.canAdd`, `watch.count` | Watchlist state and gates (UX-4d: the former `watchActive`, `watchPending`, `canAddWatch`; `watchCount` stays a provider member too) |
| `watch.status`, `writeOutcome`, `commandOutcome`, `serviceOutcome`, `statusText` | Already-classified display text; the view does not infer execution certainty |
| `watch.individual`, `watch.interval` | Writable watch mode and polling interval (0 to 60000 ms; 0 reads continuously at low priority); the provider validates changes |
| `watch.intervalMinimum` | The smallest interval the provider accepts (0 here); the interval box starts there, at 1 for a provider that does not say |
| `tree.previews.supported` | Optional Dynamic Qt Session capability; shows the tree's Preview values control when available (`tree.previews` is null where there are none) |
| `details.selectionInfo`, `details.definitions`, `details.definitionRootIndex` | Optional Dynamic metadata map and filtered definition tree for the selected endpoint before a value is read |

Actions retain the existing provider signatures:

- `tree.selectEndpoint(QModelIndex)`, `details.fieldActions.refresh()`, `.beginEdit()`, `.cancelEdit()`,
  `.apply()`, `details.calls.executeCommand()` and `.callService()`.
- `details.setScalarText(QModelIndex, QString) -> bool` takes a cell's text as it is
  typed. For a Field the draft is implicit (BA-4): the first valid change opens
  it, and a change that leaves it equal to the value read, with no invalid text
  left, closes it again. `beginEdit()` stays for hosts that open a draft
  themselves. Text that is no value leaves the row as it was and returns false.
- **The value cells (`ValueCell.qml`, BA-4).** Details shows every value in
  one cell component, a value until it is clicked or opened with F2 or Enter
  on its row, then an editor in place, one row tall: a text field, or a choice
  for a bool or an enum (with "Enter code…"). Edits are live. Enter keeps the
  value, Tab and Shift+Tab keep it and open the next or previous cell, Escape
  puts back the value the cell had when it was opened. On text that is no
  value Enter and Ctrl+Enter are refused (WL-9 C2): the editor stays open, its
  border and line 2 in the error colour, the refusal announced, and the row has
  the value the cell opened with again at once, or when its provider is no longer
  busy: the digits taken on the way are no value of anybody's, wherever the cell
  goes next. Escape, Tab,
  Shift+Tab and a click always leave, the last three
  with "Not changed: “300” · u8 takes 0 to 255." under the cell. Ctrl+Enter
  applies the draft, or executes or calls, never from text that is no value.
  A cell opens only on a row whose `editable` role is true and never while
  changes are off or the provider is busy. While its text is no value the
  cell says what it takes, from the row's `takes` role ("u8 takes 0 to 255.",
  "Enter a number.", "Enter true or false.", "Enter Idle, Run or Stop, or a
  code."); a float says what it encodes. Integers also take hex, the value's
  bits at its width (0xFF, 0x3F800000). Line 2 is whole: its laid-out
  height with `spacing` below, wrapped up to three lines from the name's x.
  After an Apply the device refused, each edited value keeps its text and
  shows its `note` role ("Not applied · device holds 3") under it.
- **No Edit button.** A Field's values are editable while it has been read,
  is writable and changes are allowed (`ValueModel::setEditOffer`, which the
  Dynamic provider and the Inspector example keep up to date). Cancel and the accent Apply show
  only while a draft exists, left of Read, which stays where it is and is grey
  meanwhile; while the write is under way all three stay, grey, and Apply says
  so. Execute and Call are the accent action of a Command and a Service.
  Apply, Execute and Call are grey while an open editor holds what cannot be sent.
- **A picked Field is read once** by Details, with changes off too (a read
  changes nothing): one read per selection, none while another is pending, none
  for a Field already read, none over a draft. A pick made in the Device tree
  while a Field's read is on the way is kept, the last one only, and goes out
  when the read has ended; while a write, a Command or a Service is on the way
  a pick is refused.
- **Details reads as the row family (BA-4·0b).** The header holds the path and
  the actions, a `ProgressLine` runs while the provider is busy, one status line
  under them says what happened last (`details.status`, or one made from the
  outcomes; two lines at most, the whole in its tooltip), and the selection's
  facts stand beside the table or above it, as the next point says.
  The tables have no root rows (`contentRoot()`),
  stripes, columns after family spec A3 (`Type.columnGap`, nothing sideways),
  and the headings Arguments, Request and Response once each. A value not yet
  sent has a 2 px accent line (`unsent`), and a response whose request changed
  since the call is italic and muted under a note (`stale`, `staleNote`). A host
  may set `title`, `infoPrefix`, `infoItem`, `actionsComponent`,
  `refusalText` and `contextHelp`.
- **Details uses the room it has (DE-3).** In an endpoint without arrays
  (`selectionInfo.compactForm`) Name ends at 14 em or its longest name, Value and
  Range are as wide as their types need, so neither a read nor another name picked
  for an enum moves a column, and the last one takes the rest of the pane. From
  52 em the facts (kind, size, ID, Modbus, one a line) are a column of 16.5 em at
  the right edge, if the longest name, value, range and type fit beside it;
  otherwise they are the lines above the table, as for every endpoint with an
  array. Both are counted from the types (the `widest*` texts), so a read, an edit,
  a fold and a dragged line never move the facts. A button stands at the same place
  in every state, and one that goes or turns grey while it has the focus gives it
  to the table's current row, never to its neighbour.
- **What was shown stays when the link ends (DE-5).** With `details.retained` the
  panel shows the selection as it was last read, italic and muted, with nothing to
  press that needs a device; a draft stays too, and can be cancelled.
  `groupRevealRequested(path)` is emitted when a breadcrumb's group is chosen, so a
  host whose provider has no `tree.revealGroup()` can show the group in its own tree.
- **Show as a picture.** `EndpointTreePanel`, `EndpointPanel` and `WatchlistPanel` emit
  `arrayPictureRequested(path)` from the menu of a row that is an array of numbers, or a number of one; the
  host shows that array, in a `TelemetryArrayPanel` for one. The menu has the item only while somebody
  listens (looked at each time the menu opens) and where `declarations.properties(path)` has `array`,
  the array's path. Both may still change.
- `addWatch() -> bool`, `removeWatch(int)`, `clearWatch()`, `refreshWatch()`,
  `startWatch()` and `stopWatch()`.
- **The Watchlist's two views (WL-2).** `watchRows` (a `WatchRows`, both
  providers) is the Watchlist as the panel shows it: the `watchlist` model's
  rows in a list, one per value with its whole path (`tree: false`, in the
  order added or, with `sorted`, by path A-Z with numbers in order), or in a
  tree grouped by path (`tree: true`): a group, the Field, its members and
  array elements, each value under the node it belongs to, only above
  something watched, in descriptor order (by `watchKey`).
  - Its rows carry the `watchlist` roles it finds by name (a role the source
    lacks reads as nothing) and its own: `sourceRow` (-1 for a node above
    values), `depth`, `branch`, `expanded`, `node` (`value`, `group`,
    `struct`, `array`, `element`), `leaves` and `nested` (a member or element
    inside a Field, whose Status and rw the Field row carries). A node's
    `name` is its path, `leafStart` where its own step starts, `typeText` from
    the source's optional `pathTypes` role, and `text`, while it is folded,
    the summary of its values (`{Gain 1.5, Enabled true}`).
  - `folded` holds the paths of the folded nodes; a fold outlives the rows
    under it, and adding a value opens the nodes above it.
    `setExpanded(row, bool)`, `expandAll()`, `collapseAll()`,
    `parentRow(row)`, `sourceRows(row)` (the values at and under a row),
    `reveal(sourceRow)` and `revealPath(path)` (the row, its parents opened), and
    `lines(row, paths)`, what a copy takes: one `path = value` line per value at and
    under the row as shown, or the paths alone. The panel copies with Ctrl+C (lines),
    Alt+Shift+C (paths) and its row menu (Copy, Copy value, Copy path); the Device
    tree copies a row's path with Ctrl+C and Alt+Shift+C as its menu's Copy path does.
  - A change of the Watchlist's rows changes only the rows it touches (the
    rows before and after are compared by path), so a row being edited keeps
    its editor while values come and go around it; a reading moves no row and
    tells the nodes above it once per event-loop turn. Switching the view or
    the sort resets the rows; the panel keeps the current value current.
  - The provider makes it, so a host needs no registered type for it. A
    provider without `watchRows` shows its `watchlist` in a list, with no
    List | Tree switch.
- **The number format (WL-3), Dynamic.** `watchFormat` (`"original"`, `"dec"`
  or `"hex"`) is how the Watchlist shows its numbers; a row may have its own
  (`setWatchRowFormat(QVariantList of rows, format) -> bool`, `""` to follow
  the Watchlist's). Formats are made from each reading's exact bits, never a
  new read (WL-9 B1): Original as the type means it (a float in its shortest
  exact text, `0.1`; a bool or an enum its word with its code, `false (0)`,
  `Idle (2)`), Dec as Original but a float with every digit its bits hold
  (`0.100000001`), Hex `0x`, uppercase, padded to the type's width, floats as
  their raw bits (`0x3FC00000`), a word keeping its word and only its code in
  hex (`Idle (0x02)`). Rows carry `shownText` (the value in the row's form),
  `valueWord` and `valueCode` (a bool's or an enum's two parts) and `format`
  (the row's own, or `""`); `text` keeps its fixed form for recording. A row's own
  format is remembered by path, so a value removed and added again, after a
  reconnect or from a project, comes back in it: `watchRowFormats() ->
  QVariantMap` (`{"device.Config.Gain": "hex"}`) and `setWatchRowFormats(map)`
  are what a project saves. `writeWatch` takes hex whatever is shown
  (`0x4000_0000` writes 2.0 to an f32; leading zeros and `_` are allowed, a
  digit past the type's width is refused in words); a number's editor opens in
  hex on a row shown in hex. A provider without `watchFormat` shows its rows'
  `text` and no format controls.
- **The "+" rows (WL-4b, WL-10b), Dynamic.** One row for the Watchlist's
  "+ Add a path", the Batch's "+ Add a Field, Command or Service" and the
  Plot's "+ Value" (`PathAddRow.qml` with the adapters `WatchAddRow.qml`,
  `BatchAddRow.qml`, `PlotAddChip.qml`), over one C++ model, `PathCompletion`
  (`QAbstractListModel`, a `QML_ELEMENT`): `source` (a provider that
  implements `PathCompletionSource`), `target` (`Watchlist`, `Batch`,
  `Plot`: the mask), `text`, `limit` (50), read-only `total`, `exact` (what
  the text names whole), `exactKind`, `best` (the row the keys start on, only
  while the text names nothing whole), `browsing` and `similar`. Roles: `kind` (KindIcon's
  name), `category`, `path`, `completion` (what Tab and a click write), `next`
  ("/", ".", "["), `typeText`, `typeScope`, `typeName`, `counts`, `access`
  (rw, r-, -w), `note` ("watched", "1 of 6 watched", "in Batch", "on Plot"),
  `colorIndex`, `runs`, `kindRunStart`, `spoken`. Invokables: `check(text)`
  (the source's words with the way on: "Tab opens it", "Tab lists its
  members", "Down picks one"), `complete(text)` (Tab: one segment) and
  `up(text)` (Ctrl+Backspace). Browsing - empty, or the text ending at a
  separator - lists that level: groups, then Fields (or a Field's members and
  elements), Commands, Services, tree order; finding is the Device tree's
  find (`TreeFilter::findIn`), the exact path first, then each kind, a name
  that starts with the last term before one that only holds it. Where that
  finds nothing the rows are the nearest ones, eight at the most, under the
  word *Similar* (`similar`, `PathFind::nearestOf`): "mtrspd" is
  `motor/Speed`; none is highlighted, and Tab takes none. The row's
  keys: Tab or Right at the end completes, else Tab leaves; Enter adds the
  highlighted row, else what the text names (a group: everything under it in
  the target's mask); Ctrl+Backspace up a segment; Esc closes the list, then
  empties the field; a click away keeps the text and never adds; a pasted
  line that names one thing, or several lines, add at once. The line under
  the field says what Enter would do, counted by kind, before Enter; a
  refusal with the error glyph and words. `checkWatchPath(text) ->
  QVariantMap` is the Watchlist's words: `{status: adds, watched, missing,
  error or empty, message (= words), adds, already, row}` ("Enter adds 3
  values from measure", "Enter adds 6 values of device/Config",
  "control/Reset is a Command: the Watchlist takes Fields. Add it to the
  Batch.", "Not on this device · Enter keeps it as a row"; `deviceName`, which
  a host sets, replaces "this device"). `addWatchPaths(QStringList) ->
  QVariantMap` adds what each line names - a group for every value under it, a
  path, a struct or array for all its values, or a line copied from the
  Watchlist (`path = value`, `path<Tab>value`) - as one step of the
  provider's `history` (see Undo and Redo): `{status, added, already, missing:
  [paths], refused: [{path, reason}], from (a group's name), serial}`. Insert,
  or Down from the last row, edits it.
- `removeWatchRows(QVariantList of rows) -> QVariantMap` (both providers)
  stops watching several rows as one step; the panel uses it for a node's ×
  and Delete. `{status: ok, invalid or refused, changed, serial}`. Without it
  the panel removes the rows one by one.
- `watchCandidate(QModelIndex) -> bool` tells whether an `endpoints` row could be
  watched, without selecting it. `addWatchMany(QVariantList of QModelIndex) ->
  QVariantMap` adds several Fields in one model change, leaving the selected
  endpoint and any open draft untouched and sending no request. The map holds
  `status` (`ok`, `refused`, `stale` or `invalid`) and the counts `added`,
  `duplicate`, `unsupported` and `capacity`.
- **The Device tree's watch boxes.** The Dynamic provider has them:
  - `watchState(QModelIndex) -> int`:
    - `-1` when nothing at or under a row can be watched (a Command, a Service, a
      Field the Watchlist cannot hold, a stale index);
    - otherwise `Qt.Unchecked`, `Qt.PartiallyChecked` or `Qt.Checked` for none,
      some or all of the values under it.
    - In Dynamic, a value is a scalar Field or a scalar or enum inside a struct
      or array Field, at any depth (S3-A). A struct's or an array's box counts
      all its values, whether its rows are open or not; a member's, an
      element's and a range row's box counts its own. Opening a struct changes
      no box.
  - `setWatchMany(QVariantList, bool watched) -> QVariantMap` watches, or stops
    watching, every value the Watchlist can hold at or under each index, in tree
    order, as one step and with no request sent. A value's row is named by its
    path: `device.Config.Gain`, `data.Samples[3]`.
    - The map holds `status` (`ok`, `refused`, `invalid`, `stale` or
      `capacity`) and `changed`, `unchanged`, `fields` (the values asked for),
      `room`, `serial` (the step's, 0 when none was recorded); Dynamic adds
      `values` (a struct's or array's values were asked) and, when adding,
      `adding` (how many rows that would add).
    - All or nothing: a group that does not fit changes nothing, and `room` says
      how many more fit.
  - Dynamic only: `watchTally(QModelIndex) -> QVariantMap` is what a box counts,
    `{watched, total, kind}`, kind `members`, `elements`, `values` or `fields`,
    for the words of a partly ticked box ("2 of 3 members watched").
    `watchRefusal(QModelIndex)` says why a Field's box is off: write only, no
    values, larger than the Watchlist reads at once (64 KiB), or a connection
    that can't read struct members.
  - Undo is the provider's `history` (see Undo and Redo): removed rows go
    back in their places, by path. In Dynamic it works while the Watchlist
    polls, and with no device.
  - `watchRevision` moves whenever a box may show something else: the Fields
    held, the tree, or whether boxes can be answered at all (a model update, a
    new connection, the Watchlist's source). A view asks `watchState` again
    then. `watchLimit` is 8192 (1024 until WL-7).
  - Nothing is answered until it can be: without a current session, or while
    the Watchlist cannot tell which Fields it holds, `watchState` is `-1` and
    no empty answer is kept. A read into Details does not hold the boxes.
  - The first question after the tree changes builds `WatchCoverage`: one walk
    collects the Field ids, the Watchlist is asked once which of them it can
    hold (a scalar, or a struct's or array's number of values), and a second
    walk builds the coverage; it stops at every endpoint, so value rows are
    never walked.

    After that each question is a hash lookup, and a change of the Watchlist
    costs one pass over the tree. An index the walk did not see (a tree since
    replaced) is `stale`.

### Host-controlled endpoint activation

`EndpointTreePanel.selectionHandler` is an optional function receiving the source
`QModelIndex` for an explicit click, Enter/Return, search activation or **Show
details** action. With no handler, the tree keeps calling the provider directly.
Watch boxes and cursor navigation do not invoke this handler. A host can route
it through its own asynchronous discard decision and reveal an existing Details
panel after accepted selection, without creating another provider or client.

Pass the index immediately to an owner that validates it. A pending decision
must retain a persistent index and invalidate it on model/session changes;
keeping a plain index in JavaScript across a reset is insufficient.

The built-in providers report `selectionRequiresDiscard` even for invalid input. A fresh
same-endpoint selection preserves its draft; a stale or cancelled request can
still be explicitly prepared again. This property does not authorize an Apply,
Execute or Call, and the library does not show a discard dialog automatically.

For a host-owned prompt, `contextMenuVisible` and `contextMenuReturnFocus` expose
the menu's visibility and borrowed pre-menu focus item. Capture that item while
the menu is visible, before native popup activation; it becomes null on close.
Opening the prompt after the menu closes avoids competing focus owners. The
host remains responsible for lifetime checks, default Cancel and focus return.

### Dynamic tree previews and typed Details

The [device-tree contract](../../../../doc/EndpointPreviews.md) describes the
Session-backed Dynamic presentation. `QtConnectionBinding::createProvider()`
attaches the existing Session's preview cache automatically; hosts do not create
another client, queue or owner loop. Providers without this optional capability
retain the existing metadata/text fallback and do not show a background-preview
toggle.

Selecting a Field exposes its wire type, access and byte size through
`selectionInfo`. `definitions` projects the selected branch of `endpoints`, with
`definitionRootIndex` locating its parent. Structure members and array ranges are
created locally from the schema. Expanding them sends no read and supplies no
invented payload. Details initially says **Not read**; Refresh performs the
explicit Field read. Command/Service metadata selection does not execute or call
the endpoint.

`EndpointTreePanel.previewValues` defaults to `false` (the owner, 14 November
2026: reading in the background is the user's choice); its toggle is available
only when `tree.previews` is offered and `supported`. The view calls
`tree.previews.setDemand(QObject* view, QVariantList sourceIndexes)` with actual visible
rows and `tree.previews.clearDemand(QObject* view)` when demand ends. Collapsed
aggregates, hidden/offscreen rows and metadata search do not create future
demand. Children resolve to their owning Field ID, including ID zero, and are
neither endpoints nor Watch candidates. An accepted request may drain after a
view is hidden; its stale completion cannot warm a replacement lease/session.

The existing progress owner services previews after foreground, Watchlist and
Batch work, with one pending request, at least 500 ms between attempts and a
5,000 ms refresh age. The Session runs only when it has work, so its progress
takes replies in but is no clock: each cycle, and the once-a-second move of the
ages shown, starts from the previews' own single-shot timer, which runs only
while rows are in view. The shared cache holds at most 64 Fields and 256 KiB of
payload, with an 8 KiB per-Field limit. At most 16 view leases each contribute
256 IDs; 256 is not a global union limit. Local expansion adds at most 4,096
descendants per model, in pages of 128 and array ranges of 256. Limit/stale/error
states stay explicit. These bounds do not guarantee a sampling frequency.

Metadata-enabled Dynamic value models additionally expose `typeText`,
`editorKind`, `editorChoices`, `editorChoicesTruncated` and `canonicalText`.
Field, Command and Service use the same editor. Boolean labels are `false (0)` /
`true (1)`; enum labels combine name and exact decimal code. Choice `text` is
the canonical string supplied to `setScalarText`, never a JavaScript Number.
Up to 256 named enum choices are shown; **Enter code…** keeps unnamed or omitted
codes editable. A missing enum metadata cache uses the text fallback.

`canonicalText` is backend-formatted from the prepared typed value, separate
from the user's incomplete or invalid input. A finite F32/F64 reads as the
shortest decimal that reads back to the same number, `0.2` and not
`0.200000003`, written out while the type's 9/17 digits reach (`100000`) and
with an exponent past them (`1e+09` for F32). A typed text that says more than
the type holds stays visible while its caption says what is held: `0.123456789`
**Encoded: 0.12345679 (f32)**. It does not claim successful
transmission or device storage. Overflow/underflow refusals do not replace the
previous typed value or send a request; existing permission and Apply gates
remain authoritative.

With a Session-backed Dynamic provider, the Watchlist and the rest of the panel
work together. While it polls, selecting an endpoint, refreshing Details, editing,
Apply, Commands, Services and Batch all work, and so do the Watchlist's own
changes: ticking boxes, adding, removing, Undo, Redo and Clear (`watchChangesWhilePolling`
is true). A change enters the list at once; a read already sent finishes as asked
and is applied to the rows still there; the next portion is planned from the rows
shown then, so every cycle reads one list. An addition between two cycles is read
at once, a removal waits for the timer; an empty list polls nothing and says so.
Each `WatchFrame` carries the `membership` its read was planned from, so a recorder
files it under the list it asked for. The read mode and the interval still wait
for polling to stop. A provider without `watchChangesWhilePolling` keeps its rows
while it polls. An open draft
(a Field edit, or the request editor a selected Command or Service opens) does not
hold the Watchlist: a watch read never touches it. Requests interleave in the
session's one ordered FIFO: the Watchlist keeps at most one portion (up to 32
Fields) in it, so a write waits behind one exchange at most, and while the write
is in flight the Watchlist sends nothing. Afterwards the written Field is read
again at once if this cycle had already read it (or had it in flight); after a
Command, Service or Batch the next cycle follows immediately instead of waiting
for the timer. A write from another panel on the same session does not stop
it either: a polling Watchlist reads its list again right after the current
cycle, a stopped one marks its values stale. A start refused because an
operation is in flight leaves `watchStatus` saying so. `busy` is this view's own work (an operation, a Batch)
and leaves the Watchlist's reads out, so Cancel and Batch editing stay available
while it polls. Several Watchlists on one session take turns: each session
progress starts with the next panel, and a Batch is never refused because the
session is busy. One Watchlist holds at most 8192 rows
(`watchlistRowLimit`); past it `addWatchMany` counts the rest as `capacity`.

**Values inside struct and array Fields (S3-A).** A row is keyed by
`WatchKey` (`WatchKey.hpp`): a whole Field's key is its id; a value's is
`id | (1 + ordinal) << 32`, the ordinal its pre-order position among the
Field type's scalar and enum leaves (members in declaration order, elements in
index order, depth first; `WatchLeaves` counts, locates and names them). A
key holds under one descriptor fingerprint only; what is saved is a path.
A cycle reads whole Fields in ReadMany portions (or FieldReads) as before,
and every value watched in one struct or array Field with one FieldRead,
through the source's optional `readMembers(field, leaves, completion)`
(ordinals ascending, 1 to 8192; answered in `completion.members`). That read
is published as `WatchFrame`s of at most 32 rows of the same cycle and portion,
each row carrying `leaf` (0 for a whole Field, else 1 + its ordinal); a series
is `id | leaf << 32`. A Field read for its values is at most 64 KiB
(`workbenchSnapshotBytes`); one whose values are written from rows at most
4 KiB (`workbenchPayloadBytes`).

`watchBindings()` gives the rows as a project saves them, `{group, name}` or
`{group, name, member}` (member as `RuntimeSchema::resolve` reads it: `Gain`,
`[3]`, `Phase[2].Offset`), and `addWatchBindings(list)` puts such rows back in
one change: `{status, added, duplicate, capacity, missing: [positions]}`.

The view consumes `readFinished(bool published)` and model `modelReset()`
signals to restore the first visible expansion. Models support their normal Qt
index/fetchMore interface. Endpoint roles are `name`, `detail`, `isEndpoint`.
Value roles are `name`, `detail`, `value`, `isAggregate`, `childCount`,
`loadedCount`, `editable`, `editorText`. Responses use the same roles except
`editable`/`editorText`; watchlist rows expose `name`, `status`, `text` (ListView
supplies `index`). Scalar display/editor values are strings, including U64/S64
and enum codes; the view never converts them through JavaScript Number.

Watchlist rows also carry the facts of their last `Ok` reading, so a consumer
never has to parse display text:

| Role | Contract |
| --- | --- |
| `sampleValue` | That reading as a `double` when it is exact; no value otherwise |
| `sampleExact` | `true` only for a finite number a double holds exactly: an integer beyond 2^53 − 1, NaN or infinity is `false` and is not plotted. Enums give their code |
| `writable` | The row accepts writes, taken from the device's endpoint table when the row is added: a value inside a Field when that Field is writable and at most 4 KiB |
| `watchKey`, `member` | The row's `WatchKey` (qulonglong) and, for a value inside a Field, its member text |
| `writeScope` | A value's write: `{field: "Config", others: 20, kind: "members"/"elements"/"values"}`; empty for a whole Field |
| `writeRefusal` | Why the row is not written from the Watchlist, in words ("device.Table is larger than one write, so one member can't be written."); empty otherwise |
| `leafStart`, `access` | Where the name's last segment starts (the prefix is drawn muted: `device.Config.` before `Gain`), and the row family's access mark, `rw` or `r-` |

The Session-backed Dynamic provider's optional `writeWatch(row, text)` writes a
watched Field from its row, as Details would: its own read, an exact draft of
`text`, the write and a confirming read. It runs on a
second view of the provider, so it never moves the Details selection or touches
its draft (the Details snapshot is marked stale, as after any write). It is
refused without permission (`canWriteWatch` false), for a read-only Field, or
while another row write is in flight (`watchWriting`). `watchWriteOutcome` says
what happened in words (confirmed, written but unconfirmed, an invalid text, the
device's refusal), `watchWriteFinished(confirmed)` signals the end, and the
Watchlist reads the row again at once: within the running cycle, or as a Read
once when it is not polling. Start during a Read once turns that cycle into the
first one of polling. A value inside a struct or array Field is written by
writing its whole Field: the Field is read, the value changed in it, and the
whole Field written and read back; the other values keep what was read (a
change the device made to them in between is overwritten). The outcome says
what was written and what reads back: "Wrote device.Config.Gain = 2 · read
back 2.", "…; the device reads back 2.5." or "…; it could not be read back.".
The row's editor says what Write all covers.
A provider that does not expose this method or `canWriteWatch` leaves its rows
read-only in the shared view.

The shared `WatchlistPanel` draws the row family's columns (Name, Value, Type,
rw, Status, ×), each at one x on every row (WL-9): Value, Type and Status are
as wide as the widest text they have shown and only grow until the list is
cleared or the zoom changes; the Name column stops at the widest name plus a
gap (at least 24 body heights), so values stay beside their names and × beside
the last column. As the room for names shrinks, rw hides, Status becomes a
mark whose word is in its tooltip, names elide to their floor, then a row's
type gives way at its right; Type never hides. rw shows on every row of a
Field, its members included. A good reading is its value alone (no dot); a
reading not made yet is "–". A row is one line, or two to four while its line
2 says something. A refused text stays held in its row, struck, with what the
device holds under it (`holdWatchText`, `dropWatchHeld`, the roles
`heldText`, `heldReason`, `heldKind`); a double-click, F2 or Enter opens it
again as it was typed, any value left in it is written, and Esc on the row
drops it; a write shows as it runs and how it
ended (`writing`, `writeOutcome`, `writtenText`, `writtenAt`); a value that changed is
marked for a second (`changedAt`). The panel uses `KindIcon` and
`ToolIcon`: a host calls `registerQmlTypes()` before loading it.

Adding, group-adding and removing Fields inserts or removes rows (only Clear
resets the model), so a persistent index — a view's current row or
selection — keeps following its Field. Each row has its own index identity: an
index kept from before a removal reads nothing rather than another row's data.

The live `TracePlot` over a provider's `plot` plots the watched values
(`TracePlot { provider: provider }`, or `TracePlot { plot: provider.plot }`); it keeps the
last ten minutes stamped with this computer's time, never starts, stops or
issues a read, and leaves a gap when a value goes stale, fails, changes session
or cannot be plotted exactly. The old `TrendPanel` and `TrendHistory` are gone
(see [History](../../../../doc/History.md)).

All model/provider display strings and tooltip details are rendered as plain
text. Names or enum labels containing markup remain literal data and cannot
request embedded images. A host that needs rich content supplies it in its own
custom panel rather than embedding HTML in these model roles.

The host serializes actions and model notifications on its Qt owner thread,
keeps the provider alive while the view or its deferred updates exist, and
implements all lifecycle/permission/error rules. Buttons forward their action to that provider; text can also be revalidated
on focus loss. The view supplies no automatic mutation replay or exactly-once
guarantee. Existing lazy array fetching remains limited to 128 immediate rows.

## Typed contracts: facets (UX-4a)

A panel reads a device through small typed contracts, one per capability, not through one
large provider. A **facet** is an abstract QObject in `Telemetry.UX` (`PanelFacet` is the
base; `QML_ELEMENT` with `QML_UNCREATABLE`: a backend makes it, QML only holds it). A
`.qml` file can declare `property ModbusMap modbusMap` and qmllint checks every member
read through it; a C++ object that derives from the facet is assigned to it, anything else
is refused. Pure virtual members are what a backend must implement; the rest answer "not
offered" until it overrides them. `PanelProvider` is the optional convenience a host hands
a panel as `provider`: it only supplies each facet (`provider.modbusMap`, null when not
offered). A host that has no provider, session or Telemetry protocol sets the facet itself.

The first facet is `ModbusMap`: `state`, `problem`, `summary`, `line(path)`, `facts(path)` (the same, one fact a line; optional),
`values(scope)`, `exportName(format)`, `exportTo(scope, file, format)` and `changed()`.
`ModbusExportDialog` takes it as `modbusMap`; `DynamicConfiguratorProvider` provides it
(`provider.modbusMap`) and a project's `ModbusMapFile` is one; a backend of your own
derives from it:

```qml
ModbusExportDialog { modbusMap: host.myMap }   // any ModbusMap
```

`tests/support/PanelFakes.hpp` holds the test backends (a `FakeModbusMap` that derives from
the facet alone); `tests/qml_layout/ModbusExport.cpp` drives the dialog with it.

### The Plot and the Batch (UX-4e)

`PlotFeed` is what `TracePlot` and `PlotAddChip` read: `traces` (the `WatchTraces` the Plot
draws, pure virtual), `canAdd` (off by default: "+ Value" and a drop of paths are offered
only where it is on), `checkPath(text)` and `addPaths(lines)`. `BatchList` is what
`BatchPanel` and `BatchAddRow` read: `items` (a model), `count`, `selection`, `pending`,
`canExecute`, `select(row)` and `execute()` are the minimum; `item` (the selected item's
`EndpointDetails`), `supported`, `status`, `attention`, `kinds`, `limits`, `transfers`,
`resumeFrom`, `canAdd`, `canExecuteFrom`/`executeFrom`, `question` (what the panel asks before it sends, as
`CallActions` has it; may still change), `repeatWords` (for a backend that has no more), `remove`, `move`, `moveTo`, `clear`,
`duplicate`, `checkDuplicate`, `checkPath`, `addPaths`, `itemCount`, `removeItems`, `lines`
and the signal `finished` answer "not offered" until a backend overrides them; the roles
the items model must carry are in `BatchList.hpp`. `provider.plot` and `provider.batch`
are the provider's, adapters over its existing methods.

```qml
TracePlot  { plot: analyzer.plotFeed }    // or traces: someWatchTraces
BatchPanel { batch: recipe.list }         // provider stays optional
```

Each panel takes its facet as a typed property that defaults from `provider`
(`TracePlot.plot`, `BatchPanel.batch`, `BatchAddRow.batch`, `PlotAddChip.plot`); a host sets
either. A `BatchPanel` or `TracePlot` with no facet shows its empty self. A drag from the
Device tree is planned and taken by the `drops` facet (`TracePlot.drops`, `BatchPanel.drops`,
defaulting from `provider.drops`); "Add to the Watchlist" is `TracePlot.watch` (UX-4f).

**Several Plots over one provider** (1.4.0; may still change). `provider.plot.traces.newPlot(parent)` gives another Plot's curves
on the same readings. Its panel takes the provider as the first one's does, and these curves beside it:

```qml
Item {
    id: dock
    readonly property WatchTraces curves: device.plot.traces.newPlot(dock)
    TracePlot {
        anchors.fill: parent
        provider: device
        traces: dock.curves
        newPlotAvailable: host.hasFreePlot
        onNewPlot: lines => host.openPlot(lines)    // there: device.plot.forPlot(itsCurves).addPaths(lines)
    }
}
```

What is dropped on it or typed in its "+ Value" is drawn on it: all or nothing against its own free curves, one step of Undo in
the provider's history (unless its traces were given another), nothing added to the Watchlist, and a value that the Watchlist
does not read is read for it, once for all Plots that show it. `TracePlot` asks the backend for that Plot by its
`traces`: `PlotFeed.forPlot(traces)` and `TreeDrops.forPlot(traces)` give its feed and its drops, so
`TracePlot { plot: device.plot.forPlot(curves); drops: device.drops }` does the same. Both are null by default: a backend that does
not override them has one Plot, and on another the panel offers no "+ Value" and takes a drop through the Watchlist
(`watch`), or says that the values belong there first; it knows another one by the feed, so such a host gives `plot` or
`provider` beside `traces` and `drops`. `newPlotAvailable` says that the host can open one more: past 8
curves "+ Value" then offers a new Plot for what is typed (Ctrl+Enter), and `newPlot(lines)` asks for it.

**A Plot of a program's own samples (Q12).** A program that has numbers and no device makes a
`PlotFeed` over a `WatchTraces` it owns and appends to it. It needs the package alone, no SDK:
`find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS configurator style)`, link
`TelemetryUX::configurator` and `TelemetryUX::style`, call `telemetry::ux::registerQmlTypes()`
before loading QML and select `TelemetryDark` (fallback `Basic`). `TracePlot` paints the Theme's
ground itself, so a plain `ApplicationWindow` shows it as the panels look:

```cpp
traces->append(QStringLiteral("analyzer/U1"), telemetry::ux::TraceReading{ns, volts});   // one sample
traces->append(QStringLiteral("analyzer/U1"), std::span<const telemetry::ux::TraceReading>(burst)); // a burst
```

No `WatchFrame`, no protocol ID, no `setPaths` (a hand-built `WatchFrame` left at its defaults
draws nothing - three statuses default to -1, "no reading" - and `append(frame)` now says so once
as a warning): the path is the name, the value is a number
(`NaN` marks "no number" and breaks the line, as everywhere), and a path fed this way counts
as watched and can be plotted at once (`plot`, `plotMany`). What is held, as for every
trace:

- **Time base.** `ns` is the sample's own time on the steady clock the frames carry
  (`std::chrono::steady_clock`, `WatchTraces::nowNs()`), so a source that samples faster
  than it delivers keeps the true time of each sample. A program with a clock of its own
  converts: `ns = nowNs() - (its now - the sample's time)`. The Plot's time of day comes
  from `anchor()`, the wall clock at one steady instant, set once by the first reading
  of the first path and never moved by `append`. A sample older than the newest joins at its
  place; one more than ten minutes older is dropped.
- **Threads.** The GUI thread only - the thread the `WatchTraces` lives in. The rings are not
  locked and the notification is queued on the application's loop. A program that samples
  elsewhere hands its readings over (a queued signal, or a mutex-guarded buffer drained on
  the GUI thread) and calls `append` there; a debug build asserts the thread.
- **Memory.** The last ten minutes and at most 65,536 readings of a path; all paths together
  at most 16,777,216 readings (256 MB), the oldest dropped first - of values no longer fed,
  then of values not plotted, the plotted last. Nothing grows without bound;
  `setRecorded`/`appendRecorded` are for a recording and are not this.
- **One notification per call**: a burst of high-rate samples is one call of the `std::span`
  form - one revision, and one `appended()` per event-loop turn however many calls.

`tests/qml_layout/IndependentPlot.cpp` is the check: the design's `AnalyzerPlot`, fed single
samples and bursts, drawn by `TracePlot` with no provider; it holds the window, the
per-path cap and the global cap. `IndependentBatch.cpp` drives `BatchPanel` with a
`BatchList` of its own (`tests/support/PlotBatchFakes.hpp`).

### The Device tree's facets (UX-4b)

`EndpointTreePanel` is typed on four facets, each a settable property that defaults from
`provider` (a `PanelProvider`, optional; null in a host that has none):

| Panel property | Facet | What it carries |
| --- | --- | --- |
| `tree` | `DeviceTree` | `endpoints` (the model), `selectedEndpointIndex`, `selectEndpoint(index)`, `revealGroup(path)` and the signal `revealGroupRequested(path)`, the model's descriptions (below), `previews` |
| `tree.previews` (`previews` on the panel) | `TreePreviews` | `supported`, `interval` (ms), `readNow()`, `setDemand(view, indexes)`, `clearDemand(view)`; null: no Values menu or column |
| `drops` | `TreeDrops` | `plan(items, target)` and `drop(items, target)` for a drag, the row menu and the keys; target `"watchlist"`, `"plot"` or `"batch"`; `forPlot(traces)`: the same with another Plot as `"plot"`; null: no drops |
| `declarations` | `ValueDeclarations` | `properties(path)` for the row menu's Properties, and its `array` for *Show as a picture*; null: neither |

`modbusMap` is a fifth property of the panel (the 4a facet). A host with a provider writes
nothing new: `EndpointTreePanel { provider: device }` takes all five from `device`. A host
without one writes `EndpointTreePanel { tree: myTree; drops: myDrops }`; a panel whose `tree`
is null shows the empty tree. The Watchlist and the Batch members the panel reads (the boxes,
"Keep only the reads") are `watch` and `batch`, defaulting from `provider` (UX-4f).

**The contract of `DeviceTree.endpoints`** is written in full in the header comment of
`DeviceTree.hpp`; in short. `endpoints` is any `QAbstractItemModel`: one column, nested rows
(groups, Fields, a Field's members), batches through `canFetchMore`/`fetchMore`; the tree reads
it only through roles found by name, so a `QStandardItemModel`, a `ListModel` or a class of
your own serves. Required roles: `name`, `detail`, `isEndpoint`. Optional roles, each with a
default when absent: `path`, `kind`, `category`, `previewChild`, `readable`, `writable`,
`typeText`, `typeSpoken`, `typeNames`, `typeName`, `accessText`, `unit`, `limitsHint`,
`rangeBeyond`, `rangeWords`, `idText`, `idWire`, `columnId`, `fieldCount`, `commandCount`,
`serviceCount`, `groupCount`, `count`, `previewEligible`, `previewAggregate`, `previewValue`,
`previewState`, `previewAgeMs`, `previewReason`.

What a plain model cannot say is asked of the **facet, with an index**, not of the model:
`pathOf(index)`, `isGroup(index)`, `indexOfPath(names)`, `indexOfGroupPath(path)`,
`endpoint(index)`, `requestHex(index)` and the properties `widestFieldType`,
`widestShortFieldType`, `fieldTotal`, `commandTotal`, `serviceTotal`, `deepestGroup`,
`fingerprint`. Each has a default computed from the roles (or "not known": -1, -2, empty), so a
backend that overrides none of them still works. **Why on the facet and not on the model:**
the alternative, an abstract model class a backend must derive from, rules out the models
people already have (a `QStandardItemModel`, a proxy, a `ListModel`); a one-class `DeviceTree`
beside them carries the rest and the model stays plain. The provider's own `EndpointModel`
answers from its descriptor and the provider's adapter forwards to it.

`tests/support/PanelFakes.hpp` has `FakeDeviceTree`, `FakeTreePreviews`, `FakeTreeDrops` and
`FakeValueDeclarations`; `tests/qml_layout/IndependentTree.cpp` drives `EndpointTreePanel` with a
plain `QStandardItemModel` and these - no provider, no session, no protocol - and relies on
nothing the contract does not say.

### Details' facets (UX-4c)

`EndpointPanel` - and so `FieldEditor`, `CommandPanel` and `ServicePanel`, which are it with a
`categoryFilter` - is typed on facets, each a settable property that defaults from `provider`
(optional). `Configurator` has `details`, `tree`, `modbusMap` and `declarations` and hands them on.

| Panel property | Facet | What it carries |
| --- | --- | --- |
| `details` | `EndpointDetails` | `selection`, `values`, `responses`, `commandSelected`, `serviceSelected`, `selectionInfo`, `definitions`, `definitionRootIndex`, `serviceResponseEndpoint`, `editing`, `canEdit`, `retained` (kept from a connection that ended), `status` (the status line), `valueNote`, `switchable`; `rereads` (`busy` by nothing but a read under an open cell, which takes text all the same); `setScalarText(index, text)`, `takeBackText(index, text)`, `closeValue()`, `setOperation(op)`, `defaultsUnder(row)`, `resetDefaultsUnder(row)`, `takeBackDefaults()`, `path(row)`, `replyProperties(row)`; the signals `readFinished(published)`, `overtaken()` (something else changes the device: a panel with an open cell answers with `stayOpen(row, text)`, and its rows stay) and `closing()` (the selection is about to be kept: an open editor gives its text now); and the base `connected`, `busy`, `allowMutations` |
| `details.fieldActions` (`fieldActions`) | `FieldActions` | `canRefresh`, `refresh()`, `canApply`, `apply()`, `reading` (the Field's own read is on its way), `beginEdit()`, `cancelEdit()`, `selectionRequiresDiscard`, `outcomeText`, `outcomeNeedsAttention`, the signal `applyFinished(confirmed)`; null: no Read, Cancel or Apply |
| `details.calls` (`calls`) | `CallActions` | `canExecute`, `executeCommand()`, `canCallService`, `callService()`, `commandOutcomeText`, `serviceOutcomeText`, `...OutcomeNeedsAttention`, `question()` (what the panel asks before it sends: `title`, the device's own `text`, and as `reason` why it may have run already; `device`, `on` and `goes` say of which device, over which connection and what exactly, for after *Run* exactly that goes or nothing; empty: it sends at once; may still change), `repeatWords()` (the last of these alone, for a backend that has no more), the signals `commandFinished`, `serviceFinished`; null: no Execute and no Call |

`tree`, `modbusMap` and `declarations` are the 4a and 4b facets (the breadcrumb's reveal, the Modbus
line, a value's Properties). `EndpointPanel { provider: device }` takes all of them from `device`; a
host without one writes `EndpointPanel { details: myDetails }`. Handed no `details` the panel shows
its empty state. The Batch's item pane is one: `BatchItemDetails` derives from `EndpointDetails`
with no actions, and `BatchPanel` hands it as `details: item`.

**The contract of the models `EndpointDetails` hands out** is written in full in the header comment of
`EndpointDetails.hpp`; in short. `values` (a Field's rows, a Command's arguments, a Service's request),
`responses` and `definitions` are any `QAbstractItemModel`: nested rows, batches through
`canFetchMore`/`fetchMore`, roles found by name. The value delegate requires `name`, `detail`, `value`,
`isAggregate`, `childCount`, `loadedCount` and, for `values`, `editable` and `editorText`;
`definitions` requires `name`, `detail`, `isEndpoint`. Every other role is optional with a stated
default (`path`, `typeText`, `kind`, `summaryKind`, `summaryParts`, `itemCount`, `unit`, `limitsHint`,
`beyond`, `beyondWords`, `defaultWords`, `defaultText`, `takes`, `canonicalText`, `editorKind`,
`editorChoices`, `editorChoicesTruncated`, `stale`, `staleNote`, `updated`, `unsent`, `unsentCount`,
`note`, `deviceText`, `rounded`, `summaryRounded`, `grid`, `gridCells`, `gridParent`). The panel also asks the model, when it has them, for
`contentRoot()`, `sectioned()`, `shape`, `deepest`, `pathOf(index)`, `indexOfPath(path)`,
`isGrid(index)`, `limitsRefusal(index, text)`, `limitsStepped(index, text, direction)`, `stale`,
`staleNote` and the signal `refreshing()`; each is optional and the panel asks before it calls.

**Units and copying.** A value's unit (the role `unit`) stands beside it and beside its dash while it is
not read, never beside a held text. A row's menu offers `Copy value`: the role `editorText`, a float's
as the shortest decimal that reads back to the same number.

**The Range column.** Where `selectionInfo.widestRange` (the longest range text of the endpoint, from its
types) is a non-empty string, a column shows the role `rangeText`. It shows while Name keeps 7.2 body
heights, and beside it Type only while Name keeps 9; it is never cut, and what gave way is in the row's
tooltip. A panel's columns are `name`, `value`, `range`, `type`; the last two are optional in the header's
menu.

**The facts beside the table (DE-3).** They need to know how wide the table can get, whatever is read into it:
`selectionInfo.compactForm` (true: no array inside) with `widestNames`, `widestValue`, `widestUnit` and
`widestType`, and for the texts `kindText` and `detailBrief`. `EndpointDetails.hpp` says what each is. A backend
that gives none of them has the facts above the table, at every width.

**The device's defaults.** Where values that take text declare a default, one line stands under their table: a button
that puts the defaults into the draft or the request, and beside it what the values become ("Kp 2.5, Ki 0.4 and 5 more"),
or, while the button is grey, why. It sends nothing; Apply, Execute, Call or Execute Batch does. After a press the line
offers Undo until the next change. A backend has the line as soon as `defaultsUnder("")` answers `declared` above 0; with
`declared` and `differing` alone it is the button and its count. `known`, `away` and `replaced` in that answer, and
`takeBackDefaults()`, give it the names, the reasons and Undo; `EndpointDetails.hpp` says what each is. These may still
change. Nobody turns the line off: with nothing declared it is not there.

`tests/support/PanelFakes.hpp` has `FakeEndpointDetails`, `FakeFieldActions` and `FakeCallActions`;
`tests/qml_layout/IndependentDetails.cpp` drives `EndpointPanel` with plain `QStandardItemModel`s and
these - a Field read, edited and applied, a Command executed, a Service called, a panel with no
actions - with no provider, session or protocol, and relies on nothing the contract does not say.

### The Watchlist's facets (UX-4d)

`WatchlistPanel` and `WatchAddRow` (and `EndpointTreePanel`'s watch boxes) read the
Watchlist through `WatchValues` and three optional abilities reached from it. Each is a
settable typed property of the panel that defaults from `provider` (a `PanelProvider`,
optional: a host with none sets the facets itself, a panel with no `watch` is an empty
Watchlist):

| Panel property | Facet | What it carries |
| --- | --- | --- |
| `watch` | `WatchValues` | `rows` (the model), `shown` (what the list or tree draws), `active`, `interval` (ms), `intervalMinimum`, `start()`, `stop()`, `refresh()`, `count`, `limit`, `readable`, `pending`, `status`, `pace`, `individual`, `readManySupported`, `requiresExplicitIndividual`, `pushAllowed`, `pushOffered`, `changesWhilePolling`, `revision`; `canAdd` / `addSelection()`, `canAddPaths`, `checkPath(text)`, `addPaths(lines)`, `removeRows(rows)`, `clear()`, `paths()`, `rowOf(path)`; writing a row: `canWrite`, `writing`, `writeOutcome` (an `Outcome`), `writeOutcomeText`, `writeOutcomeAt`, `write(row, text)`, `hold(row, text, reason)`, `dropHeld(row)`, `editPreview`, `editStep`, `rangeRefusal`, the signal `writeFinished(confirmed)`; the Device tree's boxes: `treeBoxes`, `treeState(index)`, `treeRefusal(index)`, `treeTally(index)`, `treeCandidate(index)`, `setTreeWatched(indexes, watched)`, `addTreeRows(indexes)` |
| `watch.formats` | `WatchFormats` | `format`, `ownCount`, `choose(format)`, `setRowFormat(rows, format)`, `reset()`, `differ()`; null: no format control |
| `watch.limits` | `WatchLimits` | `limits`, `rangeBeyond`, `setLimits(rows, low, high)`, `defaultLines(rows)`, `defaultsRefusal(rows)`; null: no Limits, no range marks |
| `watch.sets` | `WatchSets` | `set`, `name`, `save(file, rows)`, `load(file)`, `clear()`, `entry(row)`, `missing()`, `savedRefusal(rows)`; null: no parameter sets |
| `drops` | `TreeDrops` | the drop's plan and effect (UX-4b) |
| `declarations` | `ValueDeclarations` | a value's properties (UX-4b) |

**The minimum** is `rows`, `active`, `interval`, `setInterval()`, `start()` and `stop()`: the
panel then shows the rows as a list or a tree, Start, Stop and the interval, and nothing it
cannot do - no write box (`canWrite` false), no format, limits or sets menus (null
sub-facets), no "+" row (`canAddPaths` false), no boxes in the Device tree (`treeBoxes` false),
no drops. `tests/qml_layout/IndependentWatch.cpp` drives the panel with exactly that: the
design's `PollerWatch` over a plain `QStandardItemModel`, no provider, session or protocol, and a
second facet that adds number formats and so shows the format control. The Batch and the Plot
are the panel's `batch` and `plot` (`batch.supported`, `batch.addPaths`, `plot.traces`), defaulting
from `provider` (UX-4f); a panel with no `provider` has no Plot item and no Batch step.

**The contract of `rows`** is written in full in the header comment of `WatchValues.hpp`; in
short. `rows` is any `QAbstractItemModel`, one row per watched value; the panel never reads it
itself, it reads `shown`, which finds the roles by name, so a `QStandardItemModel`, a
`ListModel` or a class of your own serves. Required roles (the row delegate declares them):
`name` (the value's path), `status` (`"Ok"`; `"Pending"`, `"Not read"`, `"Stale"`,
`"ReadError"` or `"Failed: <why>"`; any other word is shown as it is) and `text` (the value as
text). Optional roles, each with the default a missing one reads as: `writable` (false),
`writeRefusal`, `editorKind` (`"text"`, `"bool"`, `"enum"`), `editorText`, `editorChoices`,
`editorChoicesTruncated`, `writeScope`, `typeText`, `access` (`"rw"` / `"r-"`), `unit`,
`sampleValue`, `sampleExact`, `shownText` (the value in its format; default `text`), `format`,
`valueWord`, `valueCode`, `heldText`, `heldReason`, `heldKind`, `writeOutcome` (an `Outcome` number), `writing`, `writtenText`,
`writtenAt`, `changedAt`, `pushed`, `limitsHint`, `rangeBeyond`, `rangeStatus`, `rangeWords`,
`rangeText`, `defaultShort`, `defaultWords`, `defaultText`, `watchKey` (the tree's order; without
it the rows' own), `leafStart`, `member`, `pathTypes`. A fixed fact of the contract: a
"source row" in every facet member is a row of `rows`.

**The contract of `shown`** is a `QObject` that is also a list model. The default - what the
base makes when a backend does not override `shown()` - is a `WatchRows` over `rows`, and it is
what a backend should use: it supplies the list and the tree, folds, sorting, optional columns,
and the selection. A backend that returns its own object takes on the members of `WatchRows`
the panel calls, each probed so a missing one switches off only what it serves: the properties
`tree`, `sorted`, `columns`, `selectedCount`, `count` and the invokables `select`,
`selectRange`, `selectAll`, `clearSelection`, `isSelected`, `anchorRow`, `selectedRows`,
`selectedSourceRows`, `selectedLines`, `allSourceRows`, `sourceRows`, `lines`, `cells`,
`plotValues`, `reveal`, `revealPath`, `setExpanded`, `setExpandedUnder`, `expandAll`,
`collapseAll`, `parentRow`, `branchSpan`.

**How the Dynamic provider provides them.** Small adapters in `ProviderFacets.hpp`, as for
the tree: every member forwards to the provider's method of the same meaning, `changed()`
is the provider's `stateChanged()` passed on (always, for `watch`, which the panel reads almost
whole; only when the format, the limits or the set moved, for the three abilities). The
provider's `writeKind` word is an `Outcome` on the facet: `confirmed` is `Done`, `differs`
is `Differs`, `unconfirmed` is `Unknown`, `refused` is `Refused`, and `writing` and "" are
`None` (a write on its way is `writing`).

`tests/support/ScriptedWatch.hpp` is a `WatchValues` over any object that has the provider's
flat watch members (a QML `QtObject` fixture, a C++ fake); the panel checks that drive scripted
fixtures use it, and `tests/qml_layout/IndependentWatch.cpp` uses none of it.

### The provider's QML names that facets replaced (UX-4f)

Every panel now reads its contracts and nothing else from `provider`: the last members it read
by name (the Batch's, the Plot's and the Watchlist's count and paths) are on `batch`, `plot`
and `watch`, typed on `EndpointTreePanel`, `WatchlistPanel` and `TracePlot` (`batch` on the
first two, `plot` on the Watchlist, `watch` on the Plot) and defaulting from `provider` as the
others do. Per the design's Q6 the provider's QML markers (`Q_PROPERTY`, `Q_INVOKABLE`) of
every member a facet carries are gone; the C++ methods stay, so C++ callers are unchanged.
`BatchList.item` is an `EndpointDetails*`.

| Was (QML) | Now |
| --- | --- |
| `provider.batchItems`, `batchSupported`, `batchPending` | `provider.batch.items`, `.supported`, `.pending` |
| `provider.addBatchPaths(lines)`, `removeBatchItems(uids, words)` | `provider.batch.addPaths(lines)`, `.removeItems(uids, words)` |
| `provider.executeBatchFrom(row)`, `canExecuteBatchFrom(row)`, `batchRepeatWords(row)`, `batchQuestion(row)` | `provider.batch.executeFrom(row)`, `.canExecuteFrom(row)`, `.repeatWords(row)`, `.question(row)` |
| `provider.watchTraces` | `provider.plot.traces` |
| `provider.watchlist` | `provider.watch.rows` |
| `provider.watchCount`, `watchPaths()`, `addWatchPaths(lines)` | `provider.watch.count`, `.paths()`, `.addPaths(lines)` |
| `provider.dropPlan(items, target)`, `dropOn(items, target)` | `provider.drops.plan(items, target)`, `.drop(items, target)` |
| `provider.connected`, `busy`, `allowMutations` | the same names on any facet, e.g. `provider.details.connected` (`allowMutations` is writable there) |

Kept as QML members, because no facet carries them (the host's API of design section 3.6, and the
one line `statusText`): `deviceName`, `history` (a host sets it; the facets only read it),
`statusText`, `presentationProblem`, `setPresentation()`, `watchBindings()`,
`addWatchBindings()`, `restoreWatchBindings()`, `watchRowFormats()`, `setWatchRowFormats()` and
`restoreWatchLimits()`.

## Undo and Redo (UR-1)

One kind of history, `UndoHistory` (C++, and a QML type `registerQmlTypes()`
keeps linked), over a `QUndoStack`. A host makes one for its workspace -
`UndoHistory {}` - and gives it to whatever should record into it:

- **Providers.** `history` (read and write) on `DynamicConfiguratorProvider`
  is null by default: nothing is recorded and there
  is no Undo. With one, every change of the Watchlist a user makes is one step:
  the tree's boxes (`setWatchMany`), `addWatch`, `addWatchMany`,
  `addWatchPaths`, `removeWatch`, `removeWatchRows` and `clearWatch`; in Dynamic
  the number formats too (`chooseWatchFormat`, `setWatchRowFormat`,
  `resetWatchFormats`). The maps they return hold `serial`, the step's. What a
  project or host restores is never a step: `restoreWatchBindings`,
  `addWatchBindings`, `setWatchFormat`, `setWatchRowFormats`, rows found again
  on a device.
- **The live Plot.** A Dynamic provider gives its `watchTraces()` (C++; `plot.traces` in QML) its history
  (`WatchTraces.history`, which a host with traces of its own sets there):
  `plot`, `unplot`, `setAppearance`, `setPoints` and `showPoints` are each a
  step, and `plotMany(paths)` and `unplotMany(paths)` several curves as one -
  the Watchlist's Plot (Ctrl+P) and the Plot's "Remove all curves" use them.
  A curve comes back in its place with its colour. `restore()` records
  nothing.
- **The Batch.** A Dynamic provider gives its Batch its history: add (one
  item, or `addBatchPaths`' lines as one step), remove, move (one item's moves
  within two seconds merging) and Clear, by `BatchRow.uid` with each row's
  place (`batch.items`). Rows go back whatever the connection: one of an
  earlier session comes back historical, never sent again. Execute is never a
  step, and a step waits while a Batch is in flight ("Wait for the Batch to
  finish."). `addBatchPaths` answers the step's `serial`.
- **Words.** A step names its panel: "Add device.Voltage to the Watchlist",
  "Add 4 values of device.Config to the Watchlist", "Remove 3 values from the
  Watchlist", "Clear the Watchlist", "Show device.Voltage in hex", "Show the
  Watchlist in decimal", "Show 3 values like the Watchlist", "Reset number
  formats to Original", "Plot device.Voltage", "Remove all curves from the
  Plot", "Change the curve of device.Voltage", "Change the points of
  device.Voltage", "Show measurement points", "Stack the numbers in lanes",
  "Add device.Voltage to the
  Batch", "Move device.Voltage to item 2 in the Batch", "Clear the Batch"; a
  file's names the file: "Overwrite 4 bytes in
  values.bin", "Replace 3 places in values.bin", "Restore the device's version
  in values.bin".
- **By stable identity.** A step (`UndoStep`) holds parts, `UndoPart{target,
  kind, before, after}`: a target's state as key -> fragment, a key missing
  meaning absent. Rows are kept by path with their place and their own format
  (`watch.rows`), formats by path, `""` for the Watchlist's own
  (`watch.format`), bytes by offset, `"*"` for the whole copy (`file.bytes`),
  curves by path with their place and colour (`plot.curves`), a curve's look
  by path (`plot.look`), the Plot's points (`plot.points`), its limit
  lines (`plot.limits`), its numbers stacked
  in lanes or not (`plot.stack`), a panel's columns as one arrangement by the
  panel's key (`columns`, which only Reset Columns records) and Batch items by
  uid with their place and the row (`batch.items`), never by row index or key. Undo puts every part's state before back through
  its target (`UndoTarget::applyUndoState`), redo its state after; both are
  idempotent. `UndoHistory::kinds()` lists every kind; a host declares one of
  its own with `declareKind` and implements `UndoTarget` (or `UndoFunctions`).
- **Without a device, or another one.** Rows go back by path: with no device
  they are kept as a disconnect keeps them and found again on the next device
  that has them; on a device that lacks them they come back as rows that say
  so, and the undo says it: "Undone: Remove 3 values from the Watchlist.
  device.Old.Gain is not on this device; it is back as a missing row." A step
  that finds nothing left to change is skipped and leaves the history, one
  press one step: "Skipped: Add device.Old to the Watchlist; device.Old is no
  longer in the Watchlist." The steps work while the Watchlist polls.
- **Merging.** Steps of one merge key within two seconds of each other merge:
  the earliest state before, the latest after, the newest words and serial.
  Back where they started, the step goes. The Watchlist's format choices merge,
  formats given to the same rows merge, a curve's points merge, one Batch
  item's moves merge, and so does typing in a file where it stopped (never
  across a save). Ticks and removals never merge.
- **Blocked.** A step whose target cannot change now keeps its words, greyed:
  `canUndo` is false, `undoText` stays and `blockedReason` says why ("Stop
  polling to change the Watchlist.").
- **Actions on the device are never steps.** Apply, a Watchlist row write,
  Execute, Call, Execute Batch and Write to the device push nothing and clear
  nothing. `noteIrreversible(words)` keeps their words in `irreversibleNote`
  until the next step, a step taken or `acknowledgeIrreversible()`, for the
  window's `UndoRouter` to say at the next Ctrl+Z instead of undoing. Both
  providers note them as they send: "The write to device.Config.Gain is not
  undone; write 1.5 to go back." (a row's write, with the value as last read),
  "The write to device.Config is not undone; apply the old value to go back."
  (Apply), "The Command control.Reset was sent; Undo does not take it back.",
  "The request to control.Ping was sent; Undo does not take it back." and
  "The Batch was run on the device; Undo does not take back what it sent."
  (Dynamic's Execute Batch). Their buttons' tooltips and accessible
  descriptions say it too: Apply "Write once, then read the device again. Undo
  does not take a write back.", Execute "Send the Command once. Undo does not
  take it back.", Call "Send one request. Undo does not take it back.", Execute
  Batch "Run every item on the device in order. Undo does not take back what it
  sends.", `FileEditTools`' Write to the device "... Undo changes only the copy
  on this computer.", and the Watchlist's row editor.
- **The API.** Properties `canUndo`, `canRedo`, `undoText`, `redoText`,
  `undoSerial` and `redoSerial` (the step undo or redo would take, 0 when
  none), `blockedReason` and `redoBlockedReason`, `irreversibleNote`, `limit`
  (100; setting it drops every step), `clean`, `count`. Methods `undo()`,
  `redo()`, `clear()`, `setClean()`, `noteIrreversible(words)`,
  `acknowledgeIrreversible()`, `markNoticed()` (a notice that showed what the
  undo or redo under way did says so from its `done` handler; `noticed()`
  answers for the last one taken) and `sentence(text, undone, note, outcome)`,
  the words after an undo or a redo;
  for C++ `record(text, parts, mergeKey, mergeWindowMs)` (2000 unless said; 0
  merges for as long as the key stays the same, the caller ending it by
  changing the key, as an editor does when its cell is left), `refresh()` and
  `stack()`. Signals
  `changed()`, `recorded(serial)` and `done(serial, text, undone, note,
  outcome, kinds)`, outcome `done`, `partial` or `skipped`, kinds the step's.
  Never persisted.
- **Files.** `FileContent.history` is the file's own: 1000 steps, emptied by a
  read, Reload and Discard, clean at Save. While the host writes the copy to
  the device it sets `FileContent.writing`, and the file's steps wait: "Wait
  for values.bin to finish writing to the device."

### Ctrl+Z in a window: UndoRouter, UndoScope, UndoNotice, UndoButtons

Panels take none of Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z: a window has one
`UndoRouter`, and it is the only thing that answers them.

```qml
UndoHistory { id: workspace }
UndoRouter { id: router; workspace: workspace }
// Details: what is sent is not undone.
EndpointPanel { id: details; provider: device; UndoScope.refusal: details.undoRefusal }
// A second device's tree: no watching, and Ctrl+Z does nothing there.
EndpointTreePanel { provider: compareDevice; watchBoxes: false; UndoScope.inert: true }
UndoButtons { router: router }
```

- **`UndoRouter`** (an item anywhere in the window; `registerQmlTypes()`
  keeps it linked). `workspace` is the host's history. A window that the
  router's window owns - a dock floated out of it, whose transient parent it
  is - counts as part of it. What a press does depends on where the keys are:
  - a text field takes back its own typing (Qt's), never falling through;
  - an area whose `UndoScope.inert` is set, a modal dialog and an open menu do
    nothing;
  - an area whose `UndoScope.refusal` is set says those words and undoes
    nothing;
  - anywhere else it takes one step of `active`: the history last focused (an
    area's `UndoScope.history`, else the workspace's) or last recorded into,
    whichever came later. A focus moving into a menu, a dialog or a palette
    leaves `active` as it was, so they act on what came before them.

  After an action on the device the active history's `irreversibleNote` is
  said by the first Ctrl+Z, which undoes nothing; the next press goes on.
  `undo()` and `redo()` are the Edit menu's, a toolbar's and a palette's: they
  act on `active` from anywhere, Details included, since they name their step.
  `canUndo`, `canRedo`, `undoText`, `redoText` follow `active` (a word longer
  than 50 characters, a long path, cut in the middle; `shortened()` does it),
  and `undoReason` / `redoReason` say why nothing would be taken: "Nothing to
  undo.", or a blocked step's reason. Every press and every call says what it
  did once, in `announced(text, noticed)`: the router makes the screen
  reader's announcement itself, and a host shows the words in its status line
  unless a panel's notice shows them already (`noticed`).
- **`UndoScope`** (attached): `history` (Ctrl+Z in the area takes that history's
  step - `FileViewer` sets it to its file's), `refusal` (words said instead of
  undoing - `EndpointPanel.undoRefusal` holds Details' own: "Undo does not take
  back a write. To go back, apply the old value."; over a draft "Nothing is
  written yet. Cancel puts back the values read."; for a Command or Service
  "Undo does not take back what is sent to the device.") and `inert` (nothing
  at all). The nearest area up from the keys that sets any of them decides,
  but an inert one anywhere up wins. A scope's history that records a step
  becomes `active`, as focusing it does.
- **`UndoNotice`**: a panel's line for what its last action did, with that
  step's link: "Removed device.Config.Gain · Undo". `say(message, serial,
  detail)`; the link offers Undo while the step is the one Undo would take,
  Redo once it is undone; `recording(action)` answers the serial of the step
  an action recorded. Taken anywhere, the line says how - "Undone: Remove
  device.Config.Gain from the Watchlist · Redo", what could not be put back in
  the warning colour - for its own step and for any step of its `kinds`
  (`markNoticed`). `revision` clears it when what it said no longer holds;
  `standIn` shows instead while set. The Watchlist's speaks for `watch.rows`
  and `watch.format`, the Device tree's for its own steps.
- **`UndoButtons`**: Undo and Redo pictograms over a `router`, never taking the
  keys; tooltips "Undo: Remove 3 values from the Watchlist (Ctrl+Z)", "Undo
  (Ctrl+Z)" with none, a waiting step greyed with its reason.
- **No questions.** The Watchlist clears and removes at once, said with Undo
  ("Cleared 66 values · Undo"); with no history there is no Undo, and no
  question either.
- **`EndpointTreePanel.watchBoxes`** (default true): false offers no watching
  at all - no boxes, no Add bar, no Watch in its menu - for a second device's
  tree beside the first.

## The Viewer's table

`TablePane` shows a CSV's rows, and `ModbusMapView` the values of a device's Modbus map on the same
table. A heading sorts, *Filter rows* (Ctrl+L) narrows the rows and Find (Ctrl+F, F3) walks the shown cells.

- The first `stay` columns (1; 2 in the map) do not scroll sideways, as long as they take no more than half
  the view. Both scroll bars stand beside the rows.
- A click marks a cell; a drag, Shift+click and Ctrl+click select rows. Keys: arrows, Page Up and Down, Home
  and End (with Ctrl the first and last row; with Shift a range), Ctrl+Space, Ctrl+A, Esc, Ctrl+C the
  selected rows or the cell, Ctrl+Shift+C with their titles, Menu / Shift+F10. The copies are the columns
  shown, as shown, with tabs.

`ModbusMapView` shows the Path, the Table, the function codes, the Access, the Type and the rest of the map;
*Name*, *Default*, *Origin* and *Decimal* (the address from 0 as a decimal number) are hidden at first and
come back from the header's menu. Hex addresses sort as numbers. The funnel beside the filter shows chosen
tables and accesses only. *Copy whole map* copies the whole map whatever is shown, sorted or filtered.

- **Go to address** (Ctrl+G, or `FileViewer.openGoTo()`): `12` and `0x0c` count from 0, in every table
  that has the address, the current row's first; `40013` is also read as Modicon; `h12`, `i12`, `d12` and
  `c12` name the table. What the text means stands beside it before Enter, both meanings where there are
  two; Enter goes to the first and then to the next. An address inside a value finds its row.
- **Read requests.** The selected rows say what reading them costs, `24 registers · 1 read request`:
  one table per request, no gap, at most 125 registers or 2,000 bits, no value cut in two.
- The menu copies the paths (Alt+Shift+C) and the addresses in hex, decimal or Modicon; an address cell's
  hover text says all three over the whole value.
- **Asking the host** (every decoded view of `FileViewer`). A host that sets `endpointsShown` gets
  `endpointRequested(path, place)` from the row menu: *Show details* (Enter), *Show in the Device tree*, *Add
  to Watchlist*, *Add to the Plot*. For `"details"` and `"tree"` the path is the endpoint's, without member or
  `#call`; for `"watchlist"` and `"plot"` it is the row's own value path, member or element included, and
  only a Field's rows offer them. The menu says why nothing can be asked: another firmware's map or
  descriptor, or not connected. The host does with the path what its Device tree does.

## Columns the user arranges (CO-1)

Every panel with column titles lets the user move, size and hide its columns
from the titles (the client's `doc/COLUMNS_IN_EVERY_VIEW.md`): drag the gap
after a title to size its column (before it, where the columns hang from the
right edge), double-click the gap to give the column back to the panel, drag
a title to move its column (Esc puts it back), right-click for the optional
columns, Fit, Move and Reset Columns. The titles are one Tab stop: Left and
Right go from title to title, Ctrl+Shift+Left/Right move, Alt(+Shift)+Left/
Right size by one (four) em, Shift+F10 opens the menu, Enter activates the
title (a sort where the panel sorts), Esc goes back to the rows.

- A column nobody touched stays the panel's own: its automatic width, and
  shown or hidden by room as before. Numbers never elide - a number column
  is never narrower than its widest number - and no column takes more than
  60 % of its panel; a width given to the name column is its cap.
- **`ColumnStore`** (a singleton, the same object from C++ and QML) keeps
  every panel's arrangement by key: `watchlist.list`, `watchlist.tree`,
  `deviceTree`, `details`, `batch.item`, `batch.list`, `files`,
  `viewer.table.<hash of the headings>` (one per CSV format),
  `viewer.modbus`, `viewer.values`, `viewer.descriptor`, `plot.measure`. A host sets `layouts` at
  start and saves it on `layoutsChanged`; without one nothing outlives the
  process. With `history` set, Reset Columns is a step of that Undo (kind
  `columns`); moving and sizing are undone by moving and sizing again.
- **`ColumnArrangement`** is one panel's model (its columns: id, title,
  kind, anchor, optional), **`ColumnHeader.qml`** the gestures over the
  titles a panel draws itself; a panel of the host's own can use both the
  same way.

## The Viewer's Descriptor

`DescriptorView` draws every endpoint as a tree with all a descriptor declares
in columns: **Name, Type, rw, Unit, Range, Step, Default, ID**. An empty cell
says nothing is declared. Any column but Name can be hidden, moved and sized
(key `viewer.descriptor`).

- While Name would have under 13 em, a column leaves, in this order: Step, ID,
  Default, Unit, rw, Range. Type stays. A column the user asked for in the
  header's menu leaves after all the others. A unit that left for room is read
  with the range, under **Range, unit**.
- A long range or list of names ends in "…", whole on hover and, for the
  current row, in the strip under the tree: its path, kind, type, access and
  ID, and two lines of what is declared (they scroll, and the text can be
  selected). The strip is always as high; a view too low for six rows of the
  tree does without it.
- The row's menu copies the path (Alt+Shift+C), the ID as the Device tree
  writes it (with the descriptor it is for), the row or the subtree.
- A host that can show the endpoint in its own panels sets `endpointsShown`
  and answers `endpointRequested(path, place)`, `place` being `details`,
  `tree`, `watchlist` or `plot`. For `details` and `tree` the path is the
  endpoint's (for `tree` also a group's); for `watchlist` and `plot` it is the
  row's own, a member's included (`adc/Config.Gain`). `endpointsAway` says why
  the host cannot now ("not connected"); the items then stay, switched off,
  with the reason. The Watchlist and the Plot are offered for a value of a
  Field that can be read (not for a row below an array, which stands for every
  element), the Plot where it holds a number (a bool and an enum are drawn as
  one).

## Theme and Type

Two singletons in `Telemetry.UX` give the panels, and the programs built on them, one
look:

- **`Theme`** holds colour roles. A role names what a colour does — `surface`,
  `textMuted`, `outline`, `focusRing`, `warning` with `warningContainer` — not how it
  looks.
- **`Type`** holds the type scale and the row and control heights.

The defaults are a dark set. [tests/theme_contrast](../../../../tests/theme_contrast)
checks every text pair at 4.5:1 or more and every outline and focus ring at 3:1 or
more (WCAG 2.2).

A host restyles everything by assigning roles at startup; a later change reaches every
binding too:

```qml
import Telemetry.UX
Component.onCompleted: Theme.accent = "#4fa3ff"
```

**The type scale.** `Type` takes its base from the application font, so a host sets the
body size once in C++ before the engine loads. `Qt.application.font` does not notify
later changes.

```cpp
QFont font = QGuiApplication::font();
// The compact desktop base: 10 pt (13.3 px at 96 dpi), following a larger system font.
const qreal systemPoints = font.pointSizeF() > 0 ? font.pointSizeF() : 9.0;
font.setPointSizeF(std::max(10.0, systemPoints * 10.0 / 9.0));
QGuiApplication::setFont(font);  // menus, docks and every panel follow
```

Its steps are:
- `Type.caption`: the body divided by 1.125;
- `Type.heading`: the body times 1.125²;
- `Type.body`: the body itself.

Sizes are in points, which follow display scaling; the base follows the system font.
Whether Windows' separate *Text size* setting reaches Qt is not established.

`Type.fixedFamily` is the fixed-width family for values and codes. Its default is each
platform's own: Consolas, Menlo or DejaVu Sans Mono, because `"monospace"` can fall back
to a proportional face. QML cannot read the system's fixed font, so a host that wants
exactly that sets it once from
`QFontDatabase::systemFont(QFontDatabase::FixedFont).family()`.

**Rules for panels:**
- Use at most three steps on one screen.
- Use roles, never raw colours.
- Never let colour alone carry a state; add text or a glyph.
- `textMuted` and `textSecondary` are close (about 1.2:1 against each other): never let
  them alone carry a distinction. A section label is `textSecondary` in the heading
  weight; descriptions and times are `textMuted` in the body weight.
- On a selected row, all of the row's text is `selectedForeground`; muted or secondary
  text is not drawn on `stateSelected`, and none on `buttonFill`.
- Draw a focus ring 3 px outside its control. Its contrast is then measured against
  the surface around the control, not the control's own fill: the ring is the accent
  colour, which a primary button is filled with.

**Names.** `Theme` and `Type` are short. A host with a type of the same name imports
the module under a qualifier, `import Telemetry.UX as UX`, and writes `UX.Theme.accent`.

**Another body size.** `Type.body` defaults to the application font. A host whose
controls take their font from `qtquickcontrols2.conf`, rather than from
`QGuiApplication::setFont`, assigns `Type.body` once; `caption` and `heading` follow.
For live zoom, change `Type.body` and the host controls' font together. Rows,
controls, icons and spacing follow the body; assigning those derived size tokens
directly breaks their bindings. The client provides remembered 80–200% zoom as a
host feature; the library supplies the scale, not a settings store or shortcuts.

The panels in this module already use these colour roles and size tokens.

## Event history and current problems

A program of one's own has all of this ready, with its panels: a session's `log`, `TelemetryLogPanel` and
`TelemetryProblemsPanel` ([The log, and what is wrong now](../../../../doc/QmlElements.md#the-log-and-what-is-wrong-now)). This is what they
stand on, for a host that shows the models itself.

Hosts can own a `LogModel`, a `LogFilterModel` over it, and a `ProblemsModel`
that writes new problems and their resolution to that log. These models are Qt Core alone
(`TelemetryUX::core`), run on the window's thread and own no transport. `LogModel` retains at most 2000 events;
`ProblemsModel` holds current problems by stable key, with errors before warnings.
Repeated `raise()` updates a problem without adding a duplicate log entry.
Clearing the log does not resolve problems.

A line says what happened, to what (LG-1, the designer's §7). `record()`
takes an event with its target - `kind` (the `KindIcon` glyph: `value`,
`struct`, `array`, `command`, `service`), `path` in the one path grammar,
`values` (what follows the path: `= 2`, `(true)`, `(2, 3) → 6`) - its `text`
(the outcome's words, `written · read back 2`), and either a `severity` or a
`result`: the outcome's kind, a `Telemetry.Outcome`, which alone decides the severity (`Done` and
`None`, on its way, are Info; `Accepted`, `Unknown` and `Differs` a Warning; `Refused` an Error). Words
never decide it. A `key` names one operation: a pending event under a key
shows only once the operation has run `LogModel::progressThresholdMs`
(1 s, one constant), and its outcome then takes that line's place, its time
kept; an outcome before then is the only line. A later word on the same
operation (what a refused Field holds) also replaces its line. `items` is a
grouped event's list: the row's `detail` role shows its first 20 lines and
"and 12 more", and Copy and Save as write every item under the line. The
roles `kind`, `path`, `values`, `detail` and `line` (path, values and words
as one line) join the old ones; `text` stays the words. The filter finds every word typed, in
any order, in the line, the source and the whole list, and one with a colon in the time.

`post()` takes an event from any thread and puts all that came in one turn of the window's thread in at once; use it
where many may come. With `join: true` quick writes of one path are one line, "written 37 times, last at 14:18:58".
`added(line)` tells every event once, an operation when it has ended; `appended()` only that a line was added.
`clear()` keeps what it takes away, and `undoClear()` puts it back.

`ProblemsModel::raise()` takes the same `items` for a grouped problem: one
summary line ("8 watched values wait for a device") in Problems and in the
Log, the list in its `detail`. `resolveWith(key, words, severity, items)`
resolves it with a line saying what changed ("All 8 watched values found on
Emulated device"), a warning with what is left when something is ("5 of 8
found on Emulated device · 3 are not on it"). `resolve()` without words logs
"Resolved: " and the summary's first line, never the list.

`LogLine.qml` is one such line for a host's list, as the client's Log shows
it: time, a glyph for a warning or an error only (an info keeps the slot
empty and its words quieter, `textSecondary`), the source (the kind word for
an operation, else the subsystem), then the kind glyph, a `PathLabel`, the
values and the words; the words give way to `Type.nameFloor` before the path
drops segments. A host sets `expanded` on its current row: the words show
whole (under the path when they would not fit beside it) and a grouped
event opens its list. `narrow` (below 360 px) hides the source column; the
word stays in `spoken`, which the host gives as the row's accessible name.

`DynamicConfiguratorProvider::operationOutcome(QVariantMap)` is that event
for Details' Apply, Execute and Call and a Watchlist row's write, ready for
`LogModel::record()`: "writing…", "executing…" or "calling…"
at the start (`None`), then the outcome under the same key - `device/Config.Gain = 2
· written · read back 2`, `control/Reset · executed`, `control/Scale (2, 3) →
6 · called · 19 ms`, `device/Config.Gain = 345 · refused · the device does
not take this value`, and after the read that follows a refusal of one value
" · it holds 3" in the same line. Several values in one Apply name the Field
and count them (`written · 3 values · read back`). Past the threshold the
words end with the time taken (" · 2.6 s"). Reads are not logged. A host
passes the map on as it is (`eventLog.record(outcome)`) and decides nothing
from its words; `writeOutcome`, `commandOutcome` and `serviceOutcome` stay
for status lines.

`batchOutcome(QVariantMap)` is the same for a run of the Batch: one event for
all of it, "sending 6 items…" at its start and `Batch · 5 of 6 done ·
1 refused` when it has ended, an error, a warning or neither by its worst
item, with every item and what became of it as its list. A run that only
reads is not told. A `TelemetryLog` hears both with `follow(provider)`.

Both have `changes`, which may still change: what was sent, a list of `{category, path, values, lost}`, and
`why` where an answer was lost. A `TelemetrySession` keeps account of those in its log's Problems and gives
the provider the words for the question before the same is sent again (`setUnanswered()`).

`SessionProblems` in the optional `reading` component adapts a session's
connection failures, files-only limitation and identity problem. Applications
should not log the same session failure independently. Transfer and application
problems are separate adapters owned by the host.

For a Save dialog, capture `log.text(filter.sourceRows())`, or `fileText()` with its first line, before opening the
dialog, then pass that string to `saveText(path, capturedText)` after acceptance.
Keeping numeric row indices while the dialog is open is unsafe because new
events enter at row zero. No rows are no text; without an argument `text()` is the whole log. `saveTo()` is for an immediate export of the current
rows. The host owns the file dialog and decides which models its panels show.

## Device files

A program with a `TelemetrySession` has them with two lines, `TelemetryFilesPanel` and `TelemetryFilesTabs` ([the device's
files](../../../../doc/QmlElements.md#the-devices-files)). They stand on the three panels here, which take models of the host's own. What those two ask of
them is there for every host, and *may still change*: a list with less in it (`quiet`, and `accessOffered` for its letters), one that only saves (`openable: false`), the file in front
chosen in it (`choose(path)`); Transfers without what its tab says (`openingsShown: false`) and a write that the host asks about first
(`writeAgainRequested`); a file with *Download* on its own line (`downloadOffered`), one that waits (`waitingFor`), and the device's file beside a
changed copy (`ofDevice`).

`DeviceFilesPanel` shows the device's files as a tree of their own paths - the
device's names, never renamed - with path-based selection, Open, Download and the running
transfers, each with a `ProgressLine`. The host owns the models, the dialogs and
every write to disk:

- `DeviceFilesModel` (C++, the `qt_connection` component) lists and states the
  files of a `ConnectionSession` on its own queue, with or without telemetry
  (a files-only connection lists them too), and refreshes on every new
  connection.
- `DeviceFileTransfers` (C++, the same component) downloads one file at a time
  with the SDK's `FileReader`, writes it through `QSaveFile` so a cancelled or
  failed download never leaves a truncated file under the real name, and reports
  progress, rate and time left in the designer's words. While a transfer runs
  it republishes the row on a 250 ms timer of its own, so the rate and "waiting
  for the device…" stay current while the session, waiting on the device,
  publishes nothing. It owns its readers: one whose request is still in flight
  is handed to the session when the model goes.
- `upload(path, fileIndex, localFile, deviceFolder, overwrite, viewer)` writes a
  saved copy inside the connected device's folder back to the device, in the
  same queue and rows (`UploadRole`, states `Writing` and `Written`, the
  running step in `StepRole`: `Check`, `Write`, `Save`, `Verify`):
  1. the index must still name the path; the device's file is read and
     compared with the copy's record of that path (`DeviceBytes::matches`) -
     changed since it was read, or never read here, and nothing is written
     unless `overwrite`; another size is refused;
  2. the copy is written whole with the SDK's `FileWriter`;
  3. it is saved when the device keeps files (Savable), or the row says it is
     kept until the device restarts;
  4. it is read back: those bytes become the record, marked as written
     (`DeviceBytes::keepBytes`), and the viewer's reference
     (`FileContent::refreshReference`); a byte the device keeps differently is
     counted. The copy is never changed.

  `OutcomeRole` says how it ended, for a row's buttons and colour: `Checked`,
  `ReadBackDiffers` and `NotChecked` (written); `Changed`, `NotKnown`,
  `SizeDiffers` and `NotWritable` (nothing written); `Partial` (stopped part
  way: the device's file may be part old, part new, and the record is
  forgotten); `Failed` (nothing written: the connection, a read, a cancel
  before writing). `retry(row, true)` writes it anyway after `Changed`,
  `NotKnown` or `Partial`; plain `retry(row)` tries again after `Failed` or
  `NotChecked`. A cancel waits for the request in flight and never starts the
  next step. `allowChanges`, on by default, is the program's own lock: off, an
  upload that waits, still compares or is asked for ends `Cancelled` with
  `Failed` and says so, `retry()` of one is refused, and one that writes already
  goes on to its end. The check and the write are not one step on the device: the
  protocol has no lock. Live is not paused here; a host pauses the file's
  `DeviceFileLive` while its row is active, and saves edits first - the job
  writes the copy on disk.
- The panel asks for a destination with `downloadRequested(selection)` - a save
  dialog for one file, a folder for several, kept below by the device's folders
  (`DeviceFileTransfers.localPathFor`) - for a viewer with `openRequested(file)`,
  and for the folder of a saved file with `showInFolderRequested(localPath)`.
  `localFileOf` and `urlOfLocalFile` turn a QML dialog's URL into the local path
  `download()` takes and back.
- **A program of one's own from the device's description.** `DeviceFilesPanel` emits `programRequested(file)` from the
  menu of `/telemetry/descriptor.bin`, and `FileViewer` `programRequested(localFile)` from its menu and, in a wide enough one, a button over a descriptor.
  Both are there only while a host listens; the Telemetry client opens its window *Your own Qt program*. The panel
  looks each time its menu opens, the viewer when it is made. Both may still change.
- Both C++ models need a build with the `qt_connection` component
  (`TELEMETRY_UX_BUILD_QT_CONNECTION`), which links the SDK's session; the panel
  itself is in the configurator module.

`headerShown` defaults to `true`. Set it to `false` when embedding the panel in
a host Explorer that provides its own section header, Download and Refresh
actions. This hides only the panel's header: selection, keyboard shortcuts,
context menus and request signals still work. `transfersShown` independently
controls the embedded transfer list; set it to `false` when the host shows
`DeviceTransfersPanel` in a separate dock.

### Recording Watch completions

`DynamicConfiguratorProvider::watchCompleted(const WatchFrame&)` publishes one
owned terminal result for an accepted Watch request, after native progress has
returned and before row notifications. The Qt connection adapter freezes types
and source identity before submission and copies canonical scalar/enum bytes
inside the native callback. No schema or RX view is borrowed by the frame.

A frame contains at most 32 requested IDs, including when an aggregate failure
returned no rows. Native aggregate, per-item and value statuses remain distinct.
An unavailable value has no raw bytes; it is never converted into zero. Sequence,
cycle and portion identify requests, not simultaneous device measurements.
Completion UTC and monotonic timestamps are host receipt times.

`Current` means the completion belongs to the current source at publication;
it does not promise every item succeeded or that a receiver kept the UI current.
`Failed` and `Drained` must not be published as fresh measurements. The captured
source snapshot remains meaningful after live admission retires. `sourceBinding`
is a provider-local source attachment identity, not the native admission epoch.
`exact` describes typed capture availability, separately from successful data.

A recorder consumes this signal directly on the owner thread and performs only
a bounded enqueue. Stop is allowed in the receiver; recursive polling/start is
refused during publication. A queued connection per frame would create another
unbounded queue. The host keeps the provider/session alive through accepted-work
drain, then flushes its storage before switching project or closing. Destroying
an arbitrary provider does not independently guarantee recording durability.
It covers Dynamic Watch sources. SDK/UX acquire no SQL dependency or second device FIFO.

`WatchlistPanel.startHandler(polling)` and `stopHandler()` optionally delegate
explicit actions to a host workflow. `operationActive` keeps Stop available while
that workflow prepares or flushes. Without handlers the panel calls the existing
provider methods directly. Neither adding Fields nor installing a handler starts
polling by itself.

### Closing a file view

`OpenFiles.close(row)` announces `FileContent.retiring` before removing its row.
`FileViewer` then detaches pending Inspector delegates, prepares its codec view
and stops the existing Live reader. An accepted read can still finish through
the session's normal drain; closing a view neither cancels the shared session
nor starts another read. `FileContent.stopLive()` never creates a reader.
Session-backed Live requires the SDK's `FileReader::stopAfterCurrent()` API.
The accepted request keeps its normal deadline; a genuinely lost reply can still
require recovery.

A host that destroys a standalone `FileViewer` without closing its `OpenFiles`
row calls `viewer.prepareForUnload()` first. The same optional method on a custom
codec view lets it stop its timers and detach callbacks before its Loader clears
the context. Both preparation calls are idempotent. A hidden tab pauses and
resumes its existing view; replacing or closing it is a separate operation.
Returning from Hex to decoded Values creates a stopped view: Start is explicit.
The host still keeps the content/model alive until its viewers have released it.

The tree's rows are `DeviceFileRow` (the Basic style is imported there only):
a format icon, the device's name, size and `rws` access letters in columns shared
with the headings. Selection belongs to `DeviceFilesModel` and survives a refresh
by path. A folder represents its readable files and shows a count of those
selected. A known unreadable file can be selected, but Open and Download do not
send a read for it.
The current row is highlighted and framed while the tree has the keyboard;
Space marks, Enter opens a file or folds a folder, Left and Right fold and
unfold. A failed transfer is drawn in the error colour with Retry; a saved one
offers Show in folder; Cancel all and Clear finished sit by the Transfers
heading. `LinkButton` is the link-styled action they use.

`ProgressLine` is the one progress pattern: determinate for 0..1, indeterminate
for a negative value, shown only after 400 ms and kept at least 500 ms, in the
info colours, never the accent. It keeps its place in a layout while hidden and
fades in and out. See telemetry-qt-client `doc/DEVICE_FILES.md`.
