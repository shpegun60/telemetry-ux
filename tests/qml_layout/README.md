# Configurator layout regression

This test embeds the real Configurator with a disconnected SDK ConnectionSession
and QtConnectionBinding. It performs no network or device operations. The UX
QML module is built from the current source; the SDK is consumed from an explicit
installed prefix. It does not qualify protocol behavior or physical hardware.

```sh
python3 -B tests/qml_layout/run.py --build-dir /external/layout-check \
  --sdk-prefix /installed/telemetry-sdk --qt-prefix /usr \
  --cxx g++ --cmake cmake --ninja ninja
```

The real QQuickWindow embeds the Configurator in a ColumnLayout and is resized
to 1160×800 and 820×620. Collapsed and expanded
Watchlist/Batch panels must leave usable endpoint and value trees. The test checks
scroll reach, keyboard focus visibility, an actual mouse toggle, separate Batch
response/empty geometry, a reachable custom footer, and removal of optional host
slots/panels. QML warnings fail the test. Screenshots show collapsed, expanded top,
and expanded bottom states at both sizes. Source, installed SDK, tools, executable
and image hashes are retained with the result. Use a fresh external output directory.

The outer workspace scrolls vertically once the main pane's 400 px minimum and
the advanced panels exceed the viewport; inner trees/lists retain their existing
scrolling. Hiding panels or supplying host header/footer components changes only
presentation and does not change provider ownership or its operation scheduling.

The standalone 320 × 240 Watchlist also checks wrapped controls, an exact U64
value and long error status, the visible scrollbar, window-delivered synthetic wheel events, Tab focus,
and a 65-item virtualized list without issuing reads or starting polling. Widened
to 720 px, the same list becomes one 28 px table row per Field: the value aligned
under its column title, `Ok` a dot with the status word hidden, a failure in words
under the Status title and a long one cut to one line, the small remove button
inside its row (`wide-watchlist.png`); `collapsible: false` hides the expand box. Rows
can have different heights when text wraps; as with Qt ListView in general, the
scrollbar's size and position are estimates until more rows have been laid out.

`TreeActions.cpp` drives the tree's row actions over a nested fixture (groups,
Fields, Commands) and a provider that records what it is asked to watch: Watch
and its duplicate, Watch this group across nesting in tree order, a group with
nothing to watch, Show details on a Command, Copy path through the clipboard,
the Menu key and Shift+F10, the actions refused while polling, and `find()` with
Enter (a Field is watched, a Command opens its details) and the arrow keys
between the search field and its results.

`TracePlot.cpp` also holds the curves as the processor draws them (`paintCurves()`, for the software scene graph and
a UX built without Qt Canvas Painter), a line in strips: flat, lively, steep, noisy, stepped, cut by its area and
broken by gaps, at four scales and four widths, each against the line drawn whole; not one pixel may differ by more
than 2 of 255 (none differs at all), and a lively line may take at most half of the whole line's time (it takes a quarter).

`ValueCell.cpp` drives the value cell Details and the Batch share (BA-4) alone,
over fake rows: a value until clicked, hovered with its pencil in the gap after
it, one row tall open or not, live text, the type's words only for text that is
no value (and the row a caption taller then), Enter and leaving with no value
putting the opened value back, Escape the value it had when opened, Tab and
Shift+Tab asking for the next and previous cell, a bool's and an enum's choice
as wide as its items with "Enter code…", a float's Encoded caption, and a locked
or read-only cell that never opens (`value-cell-*.png`).

`EndpointStates.qml` also gives Details a Field's read values (BA-4·0b): at
480, 360 and 280 px every row is one row tall, striped with `surfaceAlternate`,
Value and Type at one x on every row, nothing scrolls sideways, Type hides
before Name is narrower than 96 px, and line 2 and the status line say "Field"
and "Read", then "Edited, not applied" with a draft (`details-family-*.png`).

`RowMenus.cpp` opens every menu that stands on a row, a chip or a line - the
Watchlist's list and tree, Details, the Batch, the Device tree, the Plot's chips
and measurements, the device's files, JSON, the descriptor, a table, a text, the
bytes - from the keyboard and with the right button, over the demo device and in
the style TelemetryDark, whose menus are windows of their own. What the menu
stands on is taken away while it is open - the list cleared, the device gone, the
tab closed - and the menu closed: the window's shortcut works after every one, a
line of the output each. Where the menu opened is held too, but for one that opens
at the mouse (SC-1).

`UndoKeys.cpp` holds the central Undo's keys to one press, one step (UR-1): a
window with the real Configurator over a disconnected Session, Details as a host
holds them (`UndoScope.refusal`), a file in a `FileViewer`, a plain button and
text field, an inert area, a menu and a modal dialog, one `UndoRouter`. With the
keys on every place the Tab key reaches and every list, two steps are recorded
and Ctrl+Z pressed once: exactly one step is taken and said once, a text field
keeps the keys, the inert area does nothing and Details only say why. Then the
irreversible note said by the first press, Ctrl+Y and Ctrl+Shift+Z, the Edit
menu acting from Details, a notice that speaks for a step (`noticed`) and one
hidden, a blocked step's words on `UndoButtons`, the toolbar never taking the
keys, a long path cut for a menu, the file's history taken once the keys are in
its Viewer and the workspace's once it records later, the file's steps waiting
while it is written, a menu or a modal dialog taking no step and leaving
`active` as it was, and a dock floated out of the window (a window it owns)
where Ctrl+Z still takes a step and an inert area in it does nothing. `WatchTree.cpp` and `Bulk.cpp` record into a real
`UndoHistory` through `ScriptSteps.hpp` (the fixture's JavaScript as a step's
target) with a router in their windows, and check the notices' `undoNoticeLink`
(Undo, then Redo), Clear and removal with no question, and a tree with
`watchBoxes: false` offering no watching.

`WatchLook.cpp` holds the Watchlist to its design of 20 November 2026 (WL-9,
section H, checks 1-15, 19 and 21) at 100 % and 125 %, over the fixture of its
section F - the demo device and the enum `device.Mode` - and a fake provider
that formats with the real `watch_format`, refuses Gain above 10, answers when
told and counts reads: rw on every row of a Field, words with their codes in
Original, Dec and Hex, a float's every digit in Dec, the folded summary, line 2
whole (its height from its laid-out lines, clear of the focus frame), the
commit rules with Enter refused and no trap, a refused or invalid text held
struck with what the device holds and one read after a refusal, the write's
feedback (the typed value, a progress line from 400 ms, one flash, the time
flashed), one last-action line, the pace in the bar or under it, the grid's
left line, the Name cap with × after the last column, the give-way, the kinds'
glyphs and guides, and the change mark (`watch-wl9-*.png`). `DetailsTree.cpp`
adds Details' refused Apply (H 18, `details-refused-560.png`), Enter refused in
a u8 cell (H 19), each row's kind glyph (the kinds design's J 10) and "-";
`DeviceTreeKinds.cpp` rw on Config's members (H 20).

The designer's review of 20 November 2026 (section 14, part A) is held by
four programs. `DeviceTreeGroups.cpp` checks the path grammar's helpers
(`group/…/endpoint.member[i]`, escapes; older dotted keys parse as nothing) and drives the Device tree over a model shaped as a group tree will be
- groups inside groups, `typeName` on some Fields: the opening rule (seven
top-level groups or fewer open one level, eight open nothing), subgroups first,
counts in words that give way from the right with "in N groups" in the
tooltip and the accessible name, one indent step for the whole tree (16 px at
420, 8 at 280, the guides straight), `*` and "Collapse all", the context line
(`power/metrology/harmonics` over the tree, a click on a segment, a
provider's request), find by path segments (`harm/H3`) and by named type with
the run underlined in the Type cell, the kinds filter, Copy path, and the path
label alone (the drop order, the leaf's elision, the keys of a breadcrumb)
(`device-tree-groups-*.png`). `DeviceTreeKinds.cpp` holds the one tree on the
demo device: no family rows, the Commands' and Services' `control` one folder
in declaration order, the funnel with the device's totals and "Commands only ·
3 matches", the context line (`device-tree-context-*.png`,
`device-tree-kinds-funnel-*.png`). `WatchLook.cpp` (22) holds the Watchlist's
path label, the Name cap's ceiling of 40 body heights and the tree's joined
chains (`watch-list-long-path-*.png`, `watch-tree-chains-560.png`), and
`DetailsLayout.cpp` Details' breadcrumb (`details-breadcrumb-*.png`).

PL-1 (the owner's screenshots of 21 November 2026: "measure/P…r" cut with the
Item column hundreds of pixels wide, and a path that lost its group while its
arguments stayed whole) is one rule, `PathLabelChecks.hpp`, held by every path
label's program: a path is whole whenever it fits its room as the label's own
fonts measure it (QFontMetricsF, 1 px tolerance), and otherwise only whole
segments drop, the fewest that fit, the leaf whole until nothing more can drop.
`DetailsLayout.cpp` runs it on the Batch's rows from 300 to 1,200 px and back,
side by side with Details and stacked, the pointer on each row and off, with
the cell's give-way order (the arguments down to `Type.nameFloor`, then whole
segments, then the arguments hide) and the row's … and × keeping their place
(`batch-paths-760-hover.png`, `batch-paths-1200-hover.png`), and on Details'
title; `WatchLook.cpp` on the Watchlist's List; `DeviceTreeGroups.cpp` on the
context line, and on labels exactly as wide as their implicit width, the
Batch's old sizing that showed the fault. The Log shows no path label yet
(LG-1 brings one).

`PathCompletion.cpp` holds WL-10b and DD-2 (WL-10a's group fix kept) through
the real provider of a TCP connection to the demo peer serving a group tree
and admitting a Batch for it (`TcpDemoServer::setBatchFingerprint`; nothing is
executed): PathCompletion in each target - the top and a level, groups first,
then Fields, Commands, Services; finding as the Device tree finds, the same
rows and order for `harm/h3` as the tree's find; Tab one segment for a group,
a subgroup, an endpoint, a member and an element; Ctrl+Backspace; the check
line's counts by kind and its way. Then the three "+" rows driven by the keys
and the mouse: `control/` + Enter adds all of control, the suggestion row's
glyph, path label (whole segments dropping), type, rw and note, refusals in
words with the glyph, no match, pasted lines adding at once, a click away
adding nothing, Esc; the Batch's inline values (`control/Scale value=2
factor=3`, a wrong name refused), `path = value`, Ctrl+Shift+C copying the
items that paste back, changes off with "Allow changes", the rows' glyph and
verb, the status line and Execute's tooltip naming the Commands and Services,
"Keep only the reads" and one Undo; DD-2's badge counts, menu words, a group
dropped on the Batch with its words before the release; a refused drop said
after the release in all three targets; a Watchlist row, and a selection of
two by one of its rows, drawn away by the mouse in the List and in the Tree,
and what it carries dropped on the Plot; the Plot's "+ Value" with Insert, the
next curve's colour, "on Plot", past 8 curves and Ctrl+Enter off with its
reason. Then MB-1c: the demo peer serves the fixture's own Modbus map
(`modbus::Server` over the Model, `TcpDemoServer::setModbusMap`), and the
provider joins it - the header in words, a value's line (`device/Config.Gain`
a holding pair with its range, `measure/Voltage` an input pair,
`device/Config.Taps[2]` one register), a struct by its first and last address,
counts under a scope, nothing for a Command, the line in a value's properties,
and Details' Modbus line for `device/Config`, hidden for a Command; the
export (CSV rows field by field, the workbook unzipped part by part), the
Device tree's menu entry and its dialog, the Viewer's codec with and without
its descriptor and for another firmware, `ModbusMapView` loaded; and offline,
the copy `ModbusMapFile::keep` writes read back and exported through the same
dialog, a device without a map keeping none, a copy without its descriptor
unreadable.
Screenshots: `add-row-{watchlist,batch,plot}-{1200,280}.png`,
`batch-mixed-drop.png`, `batch-execute-guard.png`.

`LogLines.cpp` draws the Log's lines (LG-1) as a host's list does, a
`LogLine` in an `ItemDelegate` over a real `LogModel` and `ProblemsModel`: a
Command run is one line with its kind word, the arrow, `control/Reset` and
"executed", no glyph and quieter words; a refused write one line with the
error glyph in the error colour, `device/Config.Gain`, "= 345" and the reason
in the primary colour; a Service its request and answer, "(2, 3) → 6"; the
grouped warning one line whose current row opens its list (20 paths, then
"and 12 more") and its resolution a line saying what changed. At 900 px
nothing is cut and nothing overlaps; at 320 px the source column goes (the
accessible name keeps it), the leaf stays whole while the words elide, and
the current row's long words go under the path, whole. A line changed in
place (a pending become its outcome) shows the new words in the same row
(`log-lines-900.png`, `log-lines-320.png`, `log-lines-320-current.png`).

UX-4a: `telemetry_qml_modbus_export` (`ModbusExport.cpp`) drives `ModbusExportDialog`
through its typed `modbusMap` property with `FakeModbusMap` of `tests/support/PanelFakes.hpp`,
a backend that derives from the `ModbusMap` facet alone (no provider, session or protocol):
the count, summary, file name, the export's scope, file and format, a map changing under the
open dialog, and the property refusing an object that is no facet. `PathCompletion.cpp`
checks the provider's `modbusMap` facet against its own methods and exports through the
dialog from the real `ModbusMapFile`.

UX-4b: `telemetry_qml_independent_tree` (`IndependentTree.cpp`) drives `EndpointTreePanel` with a
plain `QStandardItemModel` and the fakes of `tests/support/PanelFakes.hpp` that derive from the
facets alone: groups and Fields shown, a group revealed and opened, selection taken and refused,
previews offered (a demand with the model's own indexes, a reading in its row, the interval and
Read now) and absent, a drop plan and a drop, a value's declarations, the tree alone with
no previews, drops or properties, and a disconnect, whose message no frame draws over the rows
it replaces. It relies only on what `DeviceTree.hpp` writes down. The
fake providers of `Bulk`, `Search`, `Standalone` and `TreeActions` hand their trees as
`FakeDeviceTree` (registered to QML as `Telemetry.Fakes` by `FakeDeviceTree::registerQml()`),
which counts and refuses selections; `DeviceTreeKinds` and `DeviceTreeNamed` use
`tests/support/EndpointModelTree.hpp`, a `DeviceTree` over a real `EndpointModel`.

UX-4c: `telemetry_qml_independent_details` (`IndependentDetails.cpp`) drives `EndpointPanel` with plain
`QStandardItemModel` tables and the fakes of `tests/support/PanelFakes.hpp` that derive from the facets
alone (`FakeEndpointDetails`, `FakeFieldActions`, `FakeCallActions`): a Field read, edited (the cell's
text reaching the facet), cancelled and applied with its outcome sentence and a failure shown as one,
changes off and the switch, a Command executed, a Service called with its response filling in, a panel
with no actions (nothing to press, `primaryAction()` does nothing, nothing sent) and a panel handed no
details. A value's Properties, wider than a pane of 300 px at the window's right edge, stay whole inside
the window, with Copy, at 900 and at 340 px. It relies only on what `EndpointDetails.hpp` writes down.
The older QML fakes of Details
(`EndpointStates`, `DetailsTree`, `MetadataTree`, `BatchAdd`) keep their QML objects and hand them to the
panel through `QmlObjectDetails` (`Telemetry.Fakes`), which turns a QML object's properties and
functions into the facets; `DetailsLayout.cpp`'s provider derives from `EndpointDetails` itself.

UX-4d: `telemetry_qml_independent_watch` (`IndependentWatch.cpp`) drives `WatchlistPanel` with the
design's `PollerWatch` (doc/AC1H_API_DESIGN.md of the client, 3.7), completed, over a plain
`QStandardItemModel` and a poller of the program's own - a facet that derives from `WatchValues`
alone, handed as `watch:`, no provider, session or protocol: the three rows shown through the
facet's own `WatchRows`, Start and Stop, the interval chosen from the list, a reading and a
failed read in their rows, and everything the facet does not offer absent (no write box, no
format, limits or sets, no "+" row, no tree boxes, no Batch or Plot). A second facet that adds
`WatchFormats` shows the format control and takes a choice and a reset. The units stay beside
the values from the List to the Tree and back and at another text size. It relies only on what
`WatchValues.hpp` writes down. The fixtures of `Narrow`, `Standalone`, `TypedWatch`, `WatchTree`,
`WatchLook`, `Bulk`, `TreeActions`, `DeviceTreeKinds` and `DeviceTreeNamed` keep their flat watch
members and hand the panel a `ScriptedWatch` (`tests/support/ScriptedWatch.hpp`), a `WatchValues`
over any object that has them.

`DetailsDefaults.cpp` holds the device's defaults under Details' table (DF-1) over the real provider of an in-process
device: the button's words and what stands beside it from 280 to 900 px, a press that writes nothing, Apply after it, Undo
with typed text, every grey state with its reason, a Command, a Service and a Batch's item, the order of Tab, a click
with an editor open above the button, a refusal that goes with its value, the line at the lower edge of a pane too low for
its table, numbers that are easily taken for others, 200 values told once, and the Watchlist's items for members of a struct: the defaults' and a parameter set's.
It goes on after a failure and names each. A part runs alone: `telemetry_qml_details_defaults <output> "waiting"`.
