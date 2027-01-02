// Reusable presentation: the caller owns the provider and all I/O. MIT.
//
// The Device tree (the designer's, 18 November 2026, and the review of 20
// November): one tree of groups, a group's subgroups first, then its
// Fields, Commands and Services, with no level for the families - a kinds
// filter (the funnel) narrows the tree to them instead. Every row says what
// it is by a glyph and a weight, every Field its type in one column that
// never hides, every group its count in words; one indent step for the
// whole tree, indent guides, the current branch's brighter; a context line
// over the tree names the group the rows in view belong to. Find filters the
// tree in place by name, path or type and steps through the matches; the
// keys fold and step as in Details; what is open survives a reconnect.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import QtQml.Models
import "TreeBranch.js" as TreeBranch
import "TreeKeys.js" as TreeKeys

ThemedPane {
    id: panel
    objectName: "endpointTreePane"
    // Optional: a host hands the facets below one by one, or hands the
    // PanelProvider that has them all (UX-4b, UX-4d, UX-4f).
    property var provider: null
    // The device's tree: endpoints, selection, reveal, previews (the model's
    // contract is written in DeviceTree.hpp). Null shows the empty tree.
    property DeviceTree tree: provider && provider.tree ? provider.tree : null
    // The Watchlist's source: the boxes (treeState, treeTally, setTreeWatched,
    // addTreeRows, treeCandidate) and its limit. Null offers no watching.
    property WatchValues watch: provider && provider.watch ? provider.watch : null
    // A drag, the menu's and the keys' drops. Null offers none.
    property TreeDrops drops: provider && provider.drops ? provider.drops : null
    // The Batch that "Keep only the reads" takes the Commands and Services out of: a BatchList.
    property BatchList batch: provider && provider.batch ? provider.batch : null
    // What the device declares of a value (the row menu's Properties).
    property ValueDeclarations declarations: provider && provider.declarations ? provider.declarations : null
    // The device's Modbus map: the export's count and dialog.
    property ModbusMap modbusMap: provider && provider.modbusMap ? provider.modbusMap : null
    // A host may defer explicit selection for a draft-discard decision. The
    // provider remains the selection owner while that decision is pending.
    property var selectionHandler: null
    // Drag and drop with nested groups (the designer's section 16). A drag
    // carries what was picked, {from: "device", items: [{kind, path}],
    // paths}, never its expansion: each target expands it in its provider,
    // at any depth. The picked rows are the extended selection (Ctrl+click,
    // Shift+click, Shift+arrows, Ctrl+Space) when the pressed row is in it,
    // else the pressed row; tree order, a row under a picked one once.
    ItemSelectionModel { id: pickModel; model: panel.searchSource }
    property int pickRevision: 0
    property var pickAnchor: null
    Connections {
        target: pickModel
        function onSelectionChanged() { ++panel.pickRevision }
        function onModelChanged() { ++panel.pickRevision }
    }
    Connections {
        target: panel.searchSource
        ignoreUnknownSignals: true
        function onModelReset() { pickModel.clearSelection(); panel.pickAnchor = null; ++panel.pickRevision }
    }
    readonly property int pickedCount: { void pickRevision; return pickModel.selectedIndexes.length }
    function isPicked(index, revision) {
        return !!index && index.valid && pickModel.model === searchSource && pickModel.isSelected(index)
    }
    function pickOnly(index) {
        pickModel.clearSelection()
        if (index && index.valid)
            pickModel.select(index, ItemSelectionModel.Select)
        pickAnchor = index && index.valid ? index : null
    }
    function pickToggle(index) {
        if (!index || !index.valid)
            return
        pickModel.select(index, ItemSelectionModel.Toggle)
        pickAnchor = index
    }
    // The shown rows from the anchor to index, picked; the rest let go.
    function pickRange(index) {
        const from = pickAnchor && pickAnchor.valid ? endpointTree.rowAtIndex(shownOf(pickAnchor)) : -1
        const to = index && index.valid ? endpointTree.rowAtIndex(shownOf(index)) : -1
        if (from < 0 || to < 0) {
            pickOnly(index)
            return
        }
        const anchor = pickAnchor
        pickModel.clearSelection()
        for (let row = Math.min(from, to); row <= Math.max(from, to); ++row)
            pickModel.select(sourceOf(endpointTree.index(row, 0)), ItemSelectionModel.Select)
        pickAnchor = anchor
    }
    // A click on a row with the keys held at its press. A plain click lets
    // every pick go and only remembers the row: it shows as the provider's
    // selection, which a provider may refuse, so a pick must not show it
    // too. Ctrl+click then picks that row and the clicked one, Shift+click
    // the shown rows between them.
    function pickClick(index, modifiers) {
        if ((modifiers & Qt.ControlModifier) !== 0) {
            if (pickedCount === 0 && pickAnchor && pickAnchor.valid)
                pickModel.select(pickAnchor, ItemSelectionModel.Select)
            pickToggle(index)
        } else if ((modifiers & Qt.ShiftModifier) !== 0) {
            pickRange(index)
        } else {
            pickModel.clearSelection()
            pickAnchor = index && index.valid ? index : null
        }
    }
    // A row's place in the tree, as rows from the root: what sorts the
    // picked rows into tree order, not click order.
    function treeOrder(index) {
        const out = []
        for (let at = index; at && at.valid; at = at.parent)
            out.unshift(at.row)
        return out
    }
    function before(a, b) {
        const x = treeOrder(a), y = treeOrder(b)
        for (let i = 0; i < Math.min(x.length, y.length); ++i)
            if (x[i] !== y[i])
                return x[i] - y[i]
        return x.length - y.length
    }
    // A row as a drop names it: {kind, path}; kind "group", "field",
    // "member", "element", "command" or "service".
    function dropItem(index) {
        if (!index || !index.valid)
            return null
        const kind = String(treeFilter.value(index, "kind") || "")
        const endpoint = treeFilter.value(index, "isEndpoint") === true
        const child = treeFilter.value(index, "previewChild") === true
        const category = Number(treeFilter.value(index, "category") || 0)
        const path = rowPath(index)
        if (path.length === 0)
            return null
        const name = String(treeFilter.value(index, "name") || "")
        const what = child ? (name.startsWith("[") ? "element" : "member")
                   : !endpoint ? "group"
                   : category === 2 || kind === "command" ? "command"
                   : category === 3 || kind === "service" ? "service" : "field"
        return { kind: what, path: path }
    }
    // What a press on index picks up: the selection when index is in it,
    // else index alone; in tree order.
    function pickedFor(index) {
        let list = []
        if (index && index.valid && isPicked(index, pickRevision))
            list = Array.from(pickModel.selectedIndexes)
        else if (index && index.valid)
            list = [index]
        list.sort(before)
        return list
    }
    function dropItems(index) {
        return pickedFor(index).map(dropItem).filter(item => item !== null)
    }
    // The badge's words under the first row: a group's counts, a Field's
    // type, "and 3 more" for a selection.
    function badgeDetail(index, picked) {
        if (picked.length > 1)
            return picked.length === 2 ? qsTr("and 1 more") : qsTr("and %L1 more").arg(picked.length - 1)
        if (!index || !index.valid)
            return ""
        const endpoint = treeFilter.value(index, "isEndpoint") === true
        const child = treeFilter.value(index, "previewChild") === true
        if (!endpoint && !child) {
            const words = []
            const count = function(role, one, many) {
                const n = Number(treeFilter.value(index, role) || 0)
                if (n > 0) words.push(n === 1 ? one : many.arg(n))
            }
            count("fieldCount", qsTr("1 Field"), qsTr("%L1 Fields"))
            count("commandCount", qsTr("1 Command"), qsTr("%L1 Commands"))
            count("serviceCount", qsTr("1 Service"), qsTr("%L1 Services"))
            return words.join(" · ")
        }
        return String(treeFilter.value(index, "typeText") || "")
    }
    // A group's counts by kind for the badge (DD-2), when one group is
    // dragged; null otherwise.
    function badgeCounts(index, picked) {
        if (picked.length > 1 || !index || !index.valid)
            return null
        if (treeFilter.value(index, "isEndpoint") === true || treeFilter.value(index, "previewChild") === true)
            return null
        return { fields: Number(treeFilter.value(index, "fieldCount") || 0),
                 commands: Number(treeFilter.value(index, "commandCount") || 0),
                 services: Number(treeFilter.value(index, "serviceCount") || 0) }
    }
    // The section-16 actions from the keyboard and the row menu, on the
    // picked rows: what each would do, counted, and doing it.
    function dropPlanFor(index, target) {
        const items = dropItems(index)
        return items.length > 0 && drops ? drops.plan(items, target) : null
    }
    // Space: every value under the picked rows into the Watchlist, or out
    // of it when every one is in it already.
    function watchPicked(index) {
        const items = dropItems(index)
        if (items.length === 0 || !drops)
            return false
        if (watchLocked) {
            say(pollingShort, pollingFull, false)
            return true
        }
        const plan = drops.plan(items, "watchlist")
        if (plan.status === "held" && watchApi) {
            // Everything is watched: Space takes it out, as the box does -
            // through the provider's watch boxes; a tree without them hands
            // the drop to its facet like any other.
            const indexes = pickedFor(index)
            return applyWatch(indexes, false, plan.from.length > 0 ? plan.from : qsTr("the picked rows"), true)
        }
        return dropOnTarget(items, "watchlist")
    }
    function dropOnTarget(items, target) {
        if (!drops)
            return false
        const result = drops.drop(items, target)
        const words = result.message || result.refusal || ""
        batchCalls = []
        if (result.status === "refused" || result.status === "empty" || !(result.added > 0)) {
            if (words.length > 0)
                say(words, words, false)
            return true
        }
        // A mixed group added to the Batch (Ctrl+B, the menu): "Keep only the
        // reads" on this line too, as on the Batch's own (DD-2). A list
        // inside the provider's map reaches JavaScript as a sequence, not an
        // Array: Array.isArray() is false for it, so its length is asked.
        const kinds = result.kinds || {}
        if (target === "batch" && result.calls && result.calls.length > 0
                && (kinds.reads || 0) + (kinds.writes || 0) > 0) {
            batchCalls = Array.from(result.calls)
            batchCallsSaid = words
        }
        say(words, words, typeof result.serial === "number" ? result.serial : 0)
        return true
    }
    // The last Ctrl+B's Commands and Services (their uids) while its words
    // stand on the line, for "Keep only the reads".
    property var batchCalls: []
    property string batchCallsSaid: ""
    function keepOnlyReads() {
        if (batchCalls.length === 0 || !batch)
            return false
        const result = batch.removeItems(batchCalls, "")
        batchCalls = []
        if (!result || result.status !== "ok")
            return false
        const words = result.removed === 1 ? qsTr("Removed 1 Command or Service from the Batch; the reads stay")
                                           : qsTr("Removed %L1 Commands and Services from the Batch; the reads stay").arg(result.removed)
        say(words, words, result.serial || 0)
        return true
    }
    // A drag of rows (DD-1): the rows it carries show so while it lasts; a
    // drop refused in this window sends the badge's ghost back to the row
    // it came from, then the fill fades.
    property bool reducedMotion: Motion.reduced
    property bool carrying: false
    property var carriedPaths: []
    property int carryRefusals: 0
    function liftCarried(paths) {
        // A list from C++ is a sequence, not an Array: taken by its length.
        carriedPaths = paths && paths.length > 0 ? Array.from(paths) : []
        carrying = carriedPaths.length > 0
        carryRefusals = Motion.refusalSerial
        Motion.dragWindow = Window.window
    }
    function endCarry() {
        carrying = false
        carriedPaths = []
    }
    function dragEnded(row, dropAction) {
        const window = Window.window
        if (Motion.dragWindow === window)
            Motion.dragWindow = null
        const refusedHere = dropAction === Qt.IgnoreAction && Motion.refusalSerial !== carryRefusals
                            && Motion.refusalWindow === window
        const root = window ? window.contentItem : null
        const badge = { url: String(dragBadge.image), width: dragBadge.width, height: dragBadge.height }
        if (!refusedHere || reducedMotion || !root || !row || badge.url.length === 0) {
            endCarry()
            return
        }
        const from = root.mapFromGlobal(Motion.refusalPoint.x, Motion.refusalPoint.y)
        const to = row.mapToItem(root, Type.padding, 0)
        const view = endpointTree.mapToItem(root, 0, 0)
        // The source row out of view: the ghost goes where it was released.
        if (to.y + row.height < view.y || to.y > view.y + endpointTree.height) {
            DropGhost.vanishAt(root, from.x, from.y, badge)
            endCarry()
            return
        }
        DropGhost.travelTo(root, from.x, from.y, to.x, to.y, badge, () => panel.endCarry())
    }
    function plotPicked(index) {
        const items = dropItems(index)
        if (items.length === 0 || !drops)
            return false
        return dropOnTarget(items, "plot")
    }
    function batchPicked(index) {
        const items = dropItems(index)
        if (items.length === 0 || !drops)
            return false
        return dropOnTarget(items, "batch")
    }
    // The menu's words for an action, its count first known (16.4).
    function actionText(plan, target) {
        if (!plan)
            return target === "watchlist" ? qsTr("Add to the Watchlist") : target === "plot" ? qsTr("Plot") : qsTr("Add to the Batch")
        const count = plan.count || 0
        if (target === "watchlist")
            return plan.status === "held" ? (count === 1 ? qsTr("Remove 1 value from the Watchlist")
                                                         : qsTr("Remove %L1 values from the Watchlist").arg(count))
                 : count === 1 ? qsTr("Add 1 value to the Watchlist") : qsTr("Add %L1 values to the Watchlist").arg(count)
        if (target === "plot")
            return count === 1 ? qsTr("Plot 1 value") : qsTr("Plot %L1 values").arg(count)
        // The Batch names what acts (DD-2): "Add 27 items to the Batch · 3 Commands · 1 Service".
        const kinds = plan.kinds || {}
        const parts = [count === 1 ? qsTr("Add 1 item to the Batch") : qsTr("Add %L1 items to the Batch").arg(count)]
        if (kinds.commands > 0)
            parts.push(kinds.commands === 1 ? qsTr("1 Command") : qsTr("%L1 Commands").arg(kinds.commands))
        if (kinds.services > 0)
            parts.push(kinds.services === 1 ? qsTr("1 Service") : qsTr("%L1 Services").arg(kinds.services))
        return parts.join(" · ")
    }
    readonly property var selectedEndpointIndex: tree ? tree.selectedEndpointIndex : undefined
    // The device's model. The tree shows it through a filter (find), so a
    // row's index is the filter's; everything the provider is asked takes
    // the device's index (sourceOf, shownOf).
    readonly property var searchSource: tree ? tree.endpoints : null
    readonly property int searchDepthLimit: 64
    // These are source-model indexes, independent of the endpoint editor.
    // Never retain them across structural changes to the source model.
    property var watchMarks: []
    property int watchMarkGeneration: 0
    // What the status line says: its UndoNotice's message.
    readonly property alias watchMarkStatus: watchNotice.message
    readonly property int groupWalkLimit: 4096
    // Whether the tree offers watching at all: its boxes, the Add bar and the
    // menu's Watch. False for a second device's tree beside the first (a
    // Compare dock), whose Watchlist is not the one on screen.
    property bool watchBoxes: true
    readonly property bool bulkWatchAvailable: watchBoxes && !!watch
    // A watch with boxes (WatchValues.treeBoxes): a box means
    // watched, at once, on Fields and on groups alike. Without them the boxes
    // mark Fields for "Add N", as before.
    readonly property bool watchApi: watchBoxes && !!watch && watch.treeBoxes
    // A provider that expands a drop itself (section 16): the row menu's
    // drops and their keys.
    readonly property bool dropActions: watchBoxes && !!drops
    // Moves whenever a box may show something else; the rows ask again then.
    readonly property int watchRevision: watchApi ? watch.revision : 0
    // Locked while polling only for a provider that cannot take changes then;
    // the Dynamic one takes them between two reads.
    readonly property bool watchLocked: !!watch && watch.active && !watch.changesWhilePolling
    // The provider's history (UR-1), else the drop facet's: the status line offers the Undo of the
    // step it speaks of while that step is the one Undo would take.
    readonly property var history: provider && provider.history ? provider.history
                                    : drops && drops.history ? drops.history : null
    readonly property string pollingShort: qsTr("Stop polling to change the Watchlist.")
    readonly property string pollingFull: qsTr("Stop polling to change the Watchlist.")
    // Off until the user turns it on: a preview reads the device in the
    // background, which nobody asked for by opening the tree.
    property bool previewValues: false
    // How often a cycle reads the Fields in view while previews are on (PV-2);
    // turning them on from the menu picks 2 s. A host saves both with its project.
    property int previewInterval: 2000
    // One of the intervals the Values menu offers.
    component PreviewEvery: MenuItem {
        required property int ms
        objectName: "endpointPreviewEvery" + ms
        text: qsTr("Every %1").arg(panel.previewIntervalText(ms))
        checkable: true
        checked: panel.previewValues && panel.previewInterval === ms
        onTriggered: {
            panel.previewInterval = ms
            panel.previewValues = true
        }
    }
    onPreviewIntervalChanged: if (previewValues && previews)
                                    previews.interval = previewInterval
    onPreviewValuesChanged: if (previewValues && previews)
                                previews.interval = previewInterval
    // Said while the tree has no rows; a host words it for its state
    // ("Reconnect to see…" after a dropped connection).
    property string emptyText: qsTr("Connect to see the device's Fields, Commands and Services.")
    function previewIntervalText(ms) {
        return ms % 1000 === 0 ? qsTr("%L1 s").arg(ms / 1000) : qsTr("%L1 ms").arg(ms)
    }
    // The tree's values in the rows; null where the backend offers none.
    readonly property TreePreviews previews: tree && tree.previews ? tree.previews : null
    readonly property bool previewsSupported: !!previews && previews.supported
    readonly property bool previewDemandActive: previewsSupported && previewValues && visible && width > 0 && height > 0 &&
        !!panel.Window.window && panel.Window.window.visible &&
        panel.Window.window.visibility !== Window.Minimized
    property TreePreviews previewDemandFacet: null
    readonly property var columnTitles: [qsTr("Name"), qsTr("Value"), qsTr("Type"), qsTr("rw")]

    // The row family's columns (family_spec A3, the Device tree design D1).
    // Type is as wide as the device's widest Field type, measured once per
    // descriptor, and never hides: a narrow tree gives way in this order -
    // rw, then Value (while previews are on) down to its least, then the
    // names down to their first characters, only then a type, row by row
    // (EndpointTreeRow). Never a horizontal scroll.
    readonly property bool valueColumnShown: previewsSupported && previewValues
    readonly property real columnGap: Math.round(Type.bodyPixels * 0.9)
    property real valueSeen: 0
    // The Value column's unit slot (the widest unit shown, grow-only, capped)
    // and its mark slot (once a shown reading is past its range, kept for the
    // tree's session, so it never toggles with readings) (VL-3c).
    property real unitSeen: 0
    property bool markSeen: false
    readonly property real unitSlot: unitSeen > 0 ? Math.min(unitSeen, Type.bodyPixels * 5) + Type.groupSpacing : 0
    readonly property real markSlot: markSeen ? Math.round(Type.bodyPixels * 0.9) + Type.spacing : 0
    function noteUnit(width) { if (width > unitSeen) unitSeen = Math.ceil(width) }
    // A model with no widestFieldType: the widest type a Field's row has shown.
    property real typeSeen: 0
    // Rows report while the tree lays them out, possibly in the middle of
    // working out a column: their widths are gathered and applied on the
    // next turn of the event loop, never during that work.
    property real valuePending: 0
    property real typePending: 0
    function noteMeasured(value, type) {
        if (value > valuePending) valuePending = value
        if (type > typePending) typePending = type
        applyMeasured.restart()
    }
    Timer {
        id: applyMeasured
        interval: 0
        onTriggered: {
            if (panel.valuePending > panel.valueSeen) panel.valueSeen = Math.ceil(panel.valuePending)
            if (panel.typePending > panel.typeSeen) panel.typeSeen = Math.ceil(panel.typePending)
        }
    }
    // Forgotten widths are collected again from the rows already laid out:
    // a row reports only when its texts change.
    function forgetMeasured() { valueSeen = 0; typeSeen = 0; unitSeen = 0; valuePending = 0; typePending = 0; remeasureLater.restart() }
    onValueColumnShownChanged: { valueSeen = 0; valuePending = 0; remeasureLater.restart() }
    Connections { target: Type; function onBodyPixelsChanged() { panel.forgetMeasured() } }
    Timer {
        id: remeasureLater
        interval: 0
        onTriggered: {
            for (let row = endpointTree.topRow; row >= 0 && row <= endpointTree.bottomRow; ++row) {
                const cell = endpointTree.itemAtCell(Qt.point(0, row))
                if (cell && typeof cell.remeasure === "function")
                    cell.remeasure()
            }
        }
    }
    TextMetrics { id: accessMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "rw" }
    TextMetrics { id: leastTypeMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "f32" }
    // The device's widest Field type, as its model knows it, and the widest
    // with its scopes cut to "…::" (the designer's review, 14.2).
    readonly property string widestFieldType: tree ? tree.widestFieldType : ""
    readonly property string widestShortFieldType: tree ? tree.widestShortFieldType : ""
    TextMetrics { id: widestMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: panel.widestFieldType }
    TextMetrics { id: widestShortMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: panel.widestShortFieldType }
    readonly property real scrollInset: endpointScroll.visible ? endpointScroll.width : 0
    // W: the widest Field type, 2 to 9.6 body heights; in either form.
    readonly property real typeWide: Math.max(Math.round(Type.bodyPixels * 2),
        Math.min(widestFieldType.length > 0 ? Math.ceil(widestMetrics.advanceWidth) : typeSeen, Math.round(Type.bodyPixels * 9.6)))
    readonly property real typeNarrow: Math.max(Math.round(Type.bodyPixels * 2),
        Math.min(widestShortFieldType.length > 0 ? Math.ceil(widestShortMetrics.advanceWidth) : typeWide, typeWide))
    // 3. The type scopes give way, for the whole column, once rw has gone
    // and Value is at its least: while a depth-3 name would keep less than
    // 7.2 body heights beside the full names. The column switches as a
    // whole, so only rows past step 5 mix forms.
    readonly property bool typeScopesCut: typeNarrow < typeWide && accessColumn === 0 &&
        roomAt(3) - (typeWide + columnGap) - (valueColumnShown ? Math.round(Type.bodyPixels * 4.2) + columnGap : 0)
            < Type.bodyPixels * 7.2
    readonly property real typeFull: typeScopesCut ? typeNarrow : typeWide
    readonly property real accessFull: Math.ceil(accessMetrics.advanceWidth)
    // A row's name x in the tree at a depth and a step: the indents, the
    // chevron, the box's slot, the glyph and its gap (90 px at depth 2, 16 px).
    function nameXAt(depth, step) {
        return depth * step + Type.indent + Type.rowHeight + Type.iconSize + Type.spacing
    }
    // What a row has from its name to its right edge, the scroll bar's (the
    // panel's padding is the margin on either side), at the full step.
    function roomAt(depth) {
        return endpointTree.width - scrollInset - nameXAt(depth, Type.indent)
    }
    // The give-way (the designer's review, 14.1): 1 rw and 3 the type
    // scopes are measured on a depth-3 row, 2 Value on a depth-2 row as
    // the kinds design had it, 4 the indent step at the descriptor's depth.
    readonly property real rowRoom: roomAt(2)
    // The optional ID column (NT-1): off by default; a host may keep the
    // user's choice. It gives way first, before rw, and the row's tooltip
    // keeps the ID whatever the column does.
    property bool idColumnShown: false
    TextMetrics { id: idMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "000:000" }
    readonly property real idFull: Math.ceil(idMetrics.advanceWidth)
    readonly property real idColumn: idColumnShown
        && roomAt(3) - (idFull + columnGap) - (accessFull + columnGap) - (typeWide + columnGap)
           - (valueWanted > 0 ? valueWanted + columnGap : 0) >= Type.bodyPixels * 7.2 ? Math.max(idFull, userWidth("id")) : 0
    readonly property real idPart: idColumn > 0 ? idColumn + columnGap : 0
    readonly property real valueWanted: valueColumnShown
        ? Math.max(Math.round(Type.bodyPixels * 4.2),
                   Math.min(valueSeen + unitSlot + markSlot, Math.round(Type.bodyPixels * 16.5), endpointTree.width * 0.4))
        : 0
    // 1. rw gives way first: shown while a depth-3 name keeps 7.2 body heights with it.
    readonly property bool accessByRoom: roomAt(3) - idPart - (accessFull + columnGap) - (typeWide + columnGap)
        - (valueWanted > 0 ? valueWanted + columnGap : 0) >= Type.bodyPixels * 7.2
    readonly property real accessColumn: shownBy("access", accessByRoom) ? Math.max(accessFull, userWidth("access")) : 0
    readonly property real accessPart: accessColumn > 0 ? accessColumn + columnGap : 0
    // 2. Value narrows to its least before a name drops below its floor.
    readonly property real valueColumn: !valueColumnShown ? 0
        : userWidth("value") > 0 ? Math.max(Math.round(Type.bodyPixels * 4.2), userWidth("value"))
        : Math.max(Math.round(Type.bodyPixels * 4.2),
                   Math.min(valueWanted, rowRoom - idPart - accessPart - (typeFull + columnGap) - columnGap - Type.nameFloor))
    // Previews off: W, always. On: what the names leave, never under three characters.
    readonly property real typeColumn: userWidth("type") > 0 ? Math.max(Math.ceil(leastTypeMetrics.advanceWidth), userWidth("type"))
        : !valueColumnShown ? typeFull
        : Math.max(Math.ceil(leastTypeMetrics.advanceWidth),
                   Math.min(typeFull, rowRoom - idPart - accessPart - (valueColumn + columnGap) - Type.nameFloor - columnGap))
    // The columns' left edges in the tree's coordinates: laid from the right
    // edge in the order the user arranged (CO-1), the last at the edge.
    readonly property var groupOrder: columnLayout.order.filter(id => id !== "name")
    readonly property var groupColumns: {
        const out = []
        for (let i = 0; i < groupOrder.length; ++i) {
            const id = groupOrder[i]
            const width = id === "value" ? valueColumn : id === "type" ? typeColumn
                        : id === "access" ? accessColumn : id === "id" ? idColumn : 0
            if (width > 0)
                out.push({id: id, width: width})
        }
        return out
    }
    readonly property real groupLeft: {
        let x = endpointTree.width - scrollInset
        for (let i = 0; i < groupColumns.length; ++i)
            x -= groupColumns[i].width + (i > 0 ? columnGap : 0)
        return x
    }
    function leftOf(id) {
        let x = groupLeft
        for (let i = 0; i < groupColumns.length; ++i) {
            if (groupColumns[i].id === id)
                return x
            x += groupColumns[i].width + columnGap
        }
        return endpointTree.width - scrollInset
    }
    readonly property real idLeft: leftOf("id")
    readonly property real accessLeft: leftOf("access")
    readonly property real typeLeft: leftOf("type")
    readonly property real valueLeft: leftOf("value")
    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    ColumnArrangement {
        id: columnLayout
        objectName: "endpointColumnLayout"
        key: "deviceTree"
        columns: [
            {id: "name", title: panel.columnTitles[0], kind: "name", anchor: "start"},
            {id: "value", title: panel.columnTitles[1], kind: "number"},
            {id: "type", title: panel.columnTitles[2], kind: "text"},
            {id: "access", title: panel.columnTitles[3], kind: "glyph", optional: true},
            {id: "id", title: qsTr("ID"), kind: "glyph"}
        ]
    }
    // The widths the user gave, in pixels at this zoom; a column never takes
    // more than 60 % of the tree.
    readonly property var userWidths: {
        void columnLayout.revision
        const out = {}
        const order = columnLayout.order
        for (let i = 0; i < order.length; ++i) {
            const ems = columnLayout.widthEms(order[i])
            if (ems > 0 && order[i] !== "name")
                out[order[i]] = Math.min(ems * Type.bodyPixels, endpointTree.width * 0.6)
        }
        return out
    }
    function userWidth(id) { return userWidths[id] || 0 }
    readonly property var userVisibility: {
        void columnLayout.revision
        return {access: columnLayout.visibility("access")}
    }
    function shownBy(id, automatic) {
        const chosen = userVisibility[id]
        return chosen === "shown" ? true : chosen === "hidden" ? false : automatic
    }
    // The header's columns as laid out now, left to right.
    readonly property var columnCells: {
        const titles = {value: columnTitles[1], type: columnTitles[2], access: columnTitles[3], id: qsTr("ID")}
        const out = [{id: "name", x: Type.padding, width: Math.max(0, groupLeft - columnGap - Type.padding),
                      title: columnTitles[0], movable: false, resizable: false, flex: true, min: Type.nameFloor}]
        const least = {value: Math.round(Type.bodyPixels * 4.2), type: Math.ceil(leastTypeMetrics.advanceWidth),
                       access: accessFull, id: idFull}
        let x = groupLeft
        for (let i = 0; i < groupColumns.length; ++i) {
            const column = groupColumns[i]
            out.push({id: column.id, x: x, width: column.width, title: titles[column.id], movable: true,
                      resizable: true, fixed: column.id === "access" || column.id === "id",
                      min: least[column.id], max: endpointTree.width * 0.6})
            x += column.width + columnGap
        }
        return out
    }
    // 4. One indent step for the whole tree (Details' rule): 16 px while a
    // name at the descriptor's depth D keeps 6 body heights (80 px), then
    // evenly less, never under 8 px (VS Code's). D is the deepest group plus
    // 2, a Field and one member level. It follows the descriptor and the
    // width, never what is open, so opening never moves a row sideways.
    readonly property int deepestGroup: tree && tree.deepestGroup >= -1 ? tree.deepestGroup : walkedDeepest
    // A model without deepestGroup: its deepest row that is not an endpoint,
    // found once per reset.
    property int walkedDeepest: 0
    readonly property int indentDepth: Math.max(1, deepestGroup + 2)
    // A device deeper than the SDK builds by default (8 levels, D = 10) is
    // one a host still reads (up to 255): its step may go down to a quarter
    // of the full one, so its deepest names keep some room.
    readonly property int producerDepth: 10
    readonly property real indentStep: {
        const nameEnd = (valueColumn > 0 ? valueLeft : typeLeft) - columnGap
        const room = nameEnd - nameXAt(0, 0) - Math.round(Type.bodyPixels * 6)
        const least = indentDepth > producerDepth ? Math.floor(Type.indent / 4) : Math.floor(Type.indent / 2)
        return Math.max(least, Math.min(Type.indent, Math.floor(room / indentDepth)))
    }
    function walkDeepest() {
        const source = searchSource
        if (!source || (tree && tree.deepestGroup >= -1)) return
        let deepest = 0
        let budget = groupWalkLimit
        const walk = function(parent, depth) {
            for (let row = 0; row < source.rowCount(parent) && budget > 0; ++row, --budget) {
                const child = source.index(row, 0, parent)
                if (source.rowCount(child) > 0 && !treeFilter.value(child, "isEndpoint") && !treeFilter.value(child, "previewChild")) {
                    deepest = Math.max(deepest, depth)
                    if (depth < searchDepthLimit) walk(child, depth + 1)
                }
            }
        }
        walk(source.index(-1, -1), 0)
        walkedDeepest = deepest
    }
    // A group's count in words, Fields first, as parts that give way from
    // the right ("7 Fields", "1 Command"); a model without the families'
    // counts gives its endpoints' count, by its category.
    function countParts(model) {
        if (typeof model.fieldCount === "number") {
            const parts = []
            if (model.fieldCount > 0) parts.push(fieldsText(model.fieldCount))
            if (model.commandCount > 0) parts.push(model.commandCount === 1 ? qsTr("1 Command") : qsTr("%L1 Commands").arg(model.commandCount))
            if (model.serviceCount > 0) parts.push(model.serviceCount === 1 ? qsTr("1 Service") : qsTr("%L1 Services").arg(model.serviceCount))
            return parts
        }
        const count = typeof model.count === "number" ? model.count : 0
        if (!(count > 0)) return []
        if (model.category === 2) return [count === 1 ? qsTr("1 Command") : qsTr("%L1 Commands").arg(count)]
        if (model.category === 3) return [count === 1 ? qsTr("1 Service") : qsTr("%L1 Services").arg(count)]
        return [fieldsText(count)]
    }
    // The whole count, with the groups under it: "7 Fields · 1 Command in 4 groups".
    function countFull(model) {
        const words = countParts(model).join(" · ")
        const groups = typeof model.groupCount === "number" ? model.groupCount : 0
        if (words.length === 0 || groups <= 0) return words
        return qsTr("%1 in %2").arg(words).arg(groups === 1 ? qsTr("1 group") : qsTr("%L1 groups").arg(groups))
    }
    // Why a Field, a member or a group of them has its box off: the
    // provider's words where it says, none from older providers.
    function refusalOf(index, revision) {
        return watchApi && index && index.valid ? watch.treeRefusal(index) : ""
    }

    function clearPreviews() {
        const prior = previewDemandFacet
        previewDemandFacet = null
        if (prior)
            prior.clearDemand(panel)
    }
    function updatePreviewDemand() {
        if (!previewDemandActive) {
            clearPreviews()
            return
        }
        const indexes = []
        // Only loaded cells intersecting the viewport, never a model traversal.
        for (let row = endpointTree.topRow; row >= 0 && row <= endpointTree.bottomRow; ++row) {
            const cell = endpointTree.itemAtCell(Qt.point(0, row))
            // A folded struct is read too: its summary is its value.
            if (!cell || !cell.visible || cell.y + cell.height <= endpointTree.contentY ||
                cell.y >= endpointTree.contentY + endpointTree.height || !cell.previewEligible)
                continue
            const index = cell.sourceIndex
            if (index && index.valid)
                indexes.push(index)
        }
        const current = previews
        if (!current)
            return
        if (previewDemandFacet && previewDemandFacet !== current)
            clearPreviews()
        previewDemandFacet = current
        current.setDemand(panel, indexes)
    }
    function suspendPreviews() {
        clearPreviews()
        if (previewDemandActive)
            previewDemandTimer.restart()
    }
    onPreviewDemandActiveChanged: suspendPreviews()
    Component.onDestruction: clearPreviews()

    // Every explicit activation passes its source index through this route.
    // Never optimistically change selectedEndpointIndex. A pick refused while a
    // Field's read is on the way is kept, the last one only, and goes the same
    // route again when the read has ended.
    function requestSelection(index) {
        if (!panel.tree || !index || !index.valid)
            return false
        const reading = kept.reading
        keptPick.clearSelection()
        // The one already shown, picked again, only drops what was kept.
        if (reading && index === panel.selectedEndpointIndex)
            return true
        const taken = typeof panel.selectionHandler === "function" ? panel.selectionHandler(index)
                                                                    : panel.tree.selectEndpoint(index)
        if (taken === false && reading)
            keptPick.select(index, ItemSelectionModel.ClearAndSelect)
        return taken
    }
    // It holds the kept index through the model's changes: a reset or the row's
    // removal drops it.
    ItemSelectionModel { id: keptPick; model: panel.tree ? panel.tree.endpoints : null }
    QtObject {
        id: kept
        readonly property var index: keptPick.hasSelection ? keptPick.selectedIndexes[0] : undefined
        readonly property var details: panel.provider && panel.provider.details ? panel.provider.details : null
        readonly property bool busy: !!details && details.busy
        // A read of the Field is what is on the way: not a write, a Command, a
        // Service or the Batch.
        readonly property bool reading: busy && !!details.fieldActions && details.fieldActions.reading === true
        readonly property bool connected: !!panel.tree && panel.tree.connected
        onConnectedChanged: if (!connected) keptPick.clearSelection()
        onBusyChanged: if (!busy && index !== undefined) keptTimer.restart()
    }
    Timer {
        id: keptTimer
        interval: 0
        onTriggered: if (kept.index !== undefined) panel.requestSelection(kept.index)
    }

    // A row's box: -1 none, else Qt.Unchecked, PartiallyChecked or Checked.
    // revision is only there so a binding asks again when it moves.
    function stateOf(index, revision) {
        return watchApi && index && index.valid ? watch.treeState(index) : -1
    }
    function fieldsText(count) {
        return count === 1 ? qsTr("1 Field") : qsTr("%L1 Fields").arg(count)
    }
    function valuesText(count) {
        return count === 1 ? qsTr("1 value") : qsTr("%L1 values").arg(count)
    }
    // What a partly ticked box counts, in words: "2 of 3 members watched".
    function tallyOf(index, revision) {
        if (!watchApi || !index || !index.valid)
            return null
        const tally = watch.treeTally(index)
        return tally && tally.total > 0 ? tally : null
    }
    // What a click on a struct's or array's box does, counted.
    function tallyHint(tally, state) {
        if (!tally)
            return ""
        if (state === Qt.PartiallyChecked)
            return qsTr("%1. Click to watch all %L2.").arg(tallyText(tally)).arg(tally.total)
        const word = tally.kind === "members" ? qsTr("members") : tally.kind === "elements" ? qsTr("elements")
                   : tally.kind === "fields" ? qsTr("Fields") : qsTr("values")
        return state === Qt.Checked ? qsTr("Click to stop watching all %L1 %2.").arg(tally.total).arg(word)
                                    : qsTr("Click to watch all %L1 %2.").arg(tally.total).arg(word)
    }
    function tallyText(tally) {
        if (!tally)
            return ""
        switch (tally.kind) {
        case "members": return qsTr("%L1 of %L2 members watched").arg(tally.watched).arg(tally.total)
        case "elements": return qsTr("%L1 of %L2 elements watched").arg(tally.watched).arg(tally.total)
        case "fields": return qsTr("%L1 of %L2 Fields watched").arg(tally.watched).arg(tally.total)
        default: return qsTr("%L1 of %L2 values watched").arg(tally.watched).arg(tally.total)
        }
    }
    // A row's path as the Watchlist names it: "device/Config.Gain",
    // "data/Samples[3]"; from the model where it has one.
    function rowPath(index) {
        return tree && index && index.valid ? tree.pathOf(index) : ""
    }
    // Ticks or unticks a row: a Field, or every Field under a group. All of
    // a group or none: a group that does not fit changes nothing.
    function toggleWatch(index) {
        if (!watchApi || !index || !index.valid)
            return false
        if (watchLocked) {
            say(pollingShort, pollingFull, false)
            return false
        }
        const state = stateOf(index, watchRevision)
        if (state < 0)
            return false
        const group = isGroup(index)
        // A struct or an array changes many rows and says so, like a group.
        const tally = tallyOf(index, watchRevision)
        // A group by its own name ("signals"), a Field or a value by its path.
        return applyWatch([index], state !== Qt.Checked, group ? nameOf(index) : rowPath(index),
                          group || (tally !== null && tally.total > 1))
    }
    // Watches or stops watching the Fields under indexes, as one change, and
    // says what it did. A single Field says nothing when it worked.
    function applyWatch(indexes, watched, label, group) {
        if (watchLocked) {
            say(pollingShort, pollingFull, false)
            return false
        }
        const result = watch.setTreeWatched(indexes, watched)
        const values = result && result.values === true
        if (!result || result.status === "capacity") {
            const adding = !result ? 0 : result.adding !== undefined ? result.adding : result.fields
            const room = result ? result.room : 0
            if (values)
                say(qsTr("No room: %L1 more values, %L2 free").arg(adding).arg(room),
                    qsTr("Watching all of %1 adds %L2 values; the Watchlist has room for %L3 more of its %L4. Remove some first.")
                        .arg(label).arg(adding).arg(room).arg(watch.limit), false)
            else
                say(qsTr("No room: %L1 more Fields, %L2 free").arg(adding).arg(room),
                    qsTr("Watching all of %1 adds %L2 Fields; the Watchlist has room for %L3 more of its %L4. Remove some first.")
                        .arg(label).arg(adding).arg(room).arg(watch.limit), false)
            return false
        }
        if (result.status === "stale" || result.status === "invalid") {
            say(qsTr("Not changed: the tree changed"),
                qsTr("The Device tree changed meanwhile, so the Watchlist is unchanged. Try again."), false)
            return false
        }
        if (result.status !== "ok") {
            say(qsTr("Not changed: %1").arg(result.status),
                qsTr("Could not change the Watchlist: %1.").arg(result.status), false)
            return false
        }
        const serial = typeof result.serial === "number" ? result.serial : 0
        if (!group && result.changed === 0)
            say("", "", false)
        else if (!group && watched)
            say(qsTr("Added %1").arg(label), qsTr("Added %1 to the Watchlist.").arg(label), serial)
        else if (!group)
            say(qsTr("Removed %1").arg(label), qsTr("Removed %1 from the Watchlist.").arg(label), serial)
        else if (result.changed === 0)
            say(watched ? qsTr("Already watched") : qsTr("Nothing watched"),
                watched ? qsTr("Everything in %1 is already watched.").arg(label)
                        : qsTr("Nothing in %1 is watched.").arg(label), false)
        else if (watched)
            say(qsTr("Added %L1").arg(result.changed),
                qsTr("Added %1 from %2 to the Watchlist.")
                    .arg(values ? valuesText(result.changed) : fieldsText(result.changed)).arg(label), serial)
        else
            say(qsTr("Removed %L1").arg(result.changed),
                qsTr("Removed %1 of %2 from the Watchlist.")
                    .arg(values ? valuesText(result.changed) : fieldsText(result.changed)).arg(label), serial)
        return result.changed > 0
    }
    // Says what the last action did, at the revision it left: a short line,
    // and the whole sentence for its tooltip and a screen reader (a status
    // line is not read out by itself; the sentence is); serial is the step it
    // recorded (0: none), which the line offers to undo. Another change of the
    // Watchlist or the tree clears it.
    function say(text, full, serial) {
        watchNotice.say(text, serial, full)
    }

    // keepNotice: the line of the last action stays - rows arriving in the
    // tree change nothing it says, and its Undo is the Watchlist's.
    function clearWatchMarks(keepNotice) {
        ++watchMarkGeneration
        watchMarks = []
        if (keepNotice !== true)
            watchNotice.clear()
        // The open menu holds a plain index too: it never outlives a change.
        if (endpointMenu.visible)
            endpointMenu.close()
        endpointMenu.target = undefined
        endpointMenu.targetIsEndpoint = false
        endpointMenu.targetIsGroup = false
    }
    // The menu's index, or null once a change has dropped it.
    function menuTarget() {
        const target = endpointMenu.target
        return target && target.valid ? target : null
    }
    function canMarkWatch(index) {
        return Boolean(bulkWatchAvailable && index && index.valid &&
                       watch.treeCandidate(index))
    }
    function isWatchMarked(index) {
        return watchMarks.some(function(item) { return item === index })
    }
    function toggleWatchMark(index) {
        if (!canMarkWatch(index)) return
        const marks = watchMarks.slice()
        const position = marks.findIndex(function(item) { return item === index })
        if (position < 0) marks.push(index)
        else marks.splice(position, 1)
        ++watchMarkGeneration
        watchMarks = marks
        watchNotice.clear()
    }
    function addMarkedWatches() {
        if (!bulkWatchAvailable || watchMarks.length === 0 || watchLocked) return
        const generation = watchMarkGeneration
        const originalWatch = watch
        const originalSource = searchSource
        const result = originalWatch.addTreeRows(watchMarks.slice())
        if (generation !== watchMarkGeneration || watch !== originalWatch || searchSource !== originalSource)
            return
        if (!result || result.status !== "ok") {
            say(qsTr("Could not add fields: %1").arg(result && result.status ? result.status : "invalid"), "", 0)
            return
        }
        const summary = qsTr("Added %1; already watched %2; unsupported %3; capacity %4")
                        .arg(result.added).arg(result.duplicate).arg(result.unsupported).arg(result.capacity)
        clearWatchMarks()
        say(summary, "", 0)
    }

    // The name of one source index, read through its named role.
    function nameOf(index) {
        if (!index || !index.valid || !searchSource)
            return ""
        nameModel.rootIndex = index.parent
        if (index.row < 0 || index.row >= nameModel.count)
            return ""
        const item = nameModel.items.get(index.row)
        return item && item.model && item.model.name !== undefined ? String(item.model.name) : ""
    }
    // Every Field under a group that the Watchlist accepts, in tree order.
    // The walk is bounded: depth 64 and 4096 visited rows; a walk cut short
    // says so.
    function groupCandidates(group) {
        if (!group || !group.valid)
            return { indexes: [], limited: false }
        return candidatesUnder(group)
    }
    // The same walk from any parent; an invalid index is the whole tree.
    function candidatesUnder(group) {
        const found = []
        let budget = groupWalkLimit
        const walk = function(parent, depth) {
            const count = searchSource.rowCount(parent)
            for (let row = 0; row < count && budget > 0; ++row) {
                const child = searchSource.index(row, 0, parent)
                --budget
                if (canMarkWatch(child))
                    found.push(child)
                if (depth + 1 < searchDepthLimit && searchSource.rowCount(child) > 0)
                    walk(child, depth + 1)
            }
        }
        if (searchSource)
            walk(group, 0)
        return { indexes: found, limited: budget <= 0 }
    }
    // Adds Fields straight to the Watchlist, apart from the ticked marks.
    function watchIndexes(indexes, label, group, limited) {
        if (!bulkWatchAvailable)
            return false
        if (watchLocked) {
            say(qsTr("Stop polling to change the Watchlist."), "", 0)
            return false
        }
        if (indexes.length === 0) {
            say(qsTr("Nothing in %1 can be watched.").arg(label), "", 0)
            return false
        }
        const originalWatch = watch
        const result = originalWatch.addTreeRows(indexes)
        if (watch !== originalWatch)
            return false
        if (!result || result.status !== "ok") {
            say(qsTr("Could not watch %1: %2").arg(label).arg(result && result.status ? result.status : "invalid"), "", 0)
            return false
        }
        if (!group)
            say(result.added === 1 ? qsTr("Watching %1.").arg(label) :
                result.duplicate === 1 ? qsTr("%1 is already watched.").arg(label) :
                result.capacity === 1 ? qsTr("The Watchlist is full; %1 was not added.").arg(label) :
                qsTr("%1 cannot be watched.").arg(label), "", 0)
        else
            say(qsTr("Watching %1 from %2; already watched %3; unsupported %4; capacity %5")
                    .arg(result.added).arg(label).arg(result.duplicate).arg(result.unsupported).arg(result.capacity) +
                (limited ? qsTr("; stopped after %1 rows").arg(groupWalkLimit) : ""), "", 0)
        return result.added > 0
    }
    function watchIndex(index) {
        if (watchApi)
            return stateOf(index, watchRevision) >= 0 ? applyWatch([index], true, rowPath(index), false) : false
        return canMarkWatch(index) ? watchIndexes([index], rowPath(index), false, false) : false
    }
    function watchGroup(index) {
        if (watchApi)
            return applyWatch([index], true, nameOf(index), true)
        const walk = groupCandidates(index)
        return watchIndexes(walk.indexes, rowPath(index), true, walk.limited)
    }
    // Every Field of the device the Watchlist can hold, in tree order, up to
    // its row limit (the rest is counted as capacity). For a host's menu too.
    function watchAll() {
        if (!searchSource)
            return false
        if (watchApi) {
            const roots = []
            for (let row = 0; row < searchSource.rowCount(); ++row)
                roots.push(searchSource.index(row, 0))
            return applyWatch(roots, true, qsTr("the device"), true)
        }
        const walk = candidatesUnder(searchSource.index(-1, -1))
        return watchIndexes(walk.indexes, qsTr("the device"), true, walk.limited)
    }
    // An endpoint's ID, {idText: "1:0", idWire: "0x00010000"}, or null on a
    // group and on the rows inside a Field (NT-1).
    function idOf(index) {
        if (!tree || !index || !index.valid)
            return null
        const info = tree.endpoint(index)
        return info && typeof info.idText === "string" && info.idText.length > 0 ? info : null
    }
    // The row as code (NT-1), in the forms the SDK accepts for its path
    // (doc/user/API-CHEATSHEET.md): "device" (the firmware's own model),
    // "static" (the generated C++ client), "typescript" (the generated
    // TypeScript client) or "dynamic" (the Dynamic C++ client). A Field
    // reads (a write-only one writes), a Command or a Service is called; a
    // row inside a Field reads its Field and returns the part. "" on a group.
    function codeFor(index, form) {
        if (!index || !index.valid)
            return ""
        const path = rowPath(index)
        if (path.length === 0 || isGroup(index))
            return ""
        const info = tree ? tree.endpoint(index) : ({})
        const endpoint = info && typeof info.category === "number"
        const category = endpoint ? info.category : 1
        const op = category !== 1 ? "call" : endpoint && info.readable === false && info.writable === true ? "write" : "read"
        const quoted = "\"" + path.replace(/\\/g, "\\\\").replace(/"/g, "\\\"") + "\""
        const single = "'" + path.replace(/\\/g, "\\\\").replace(/'/g, "\\'") + "'"
        if (form === "device")
            return "telemetry::" + op + "<model, " + quoted + ">(" + (op === "write" ? "value" : "") + ")"
        if (form === "static")
            return "device." + op + "<" + quoted + ">(" + (op === "write" ? "value, cb" : op === "read" ? "cb" : "") + ")"
        if (form === "typescript")
            return "await device." + op + "(" + single + (op === "write" ? ", value" : "") + ")"
        if (form === "dynamic")
            return "client.endpoint(" + quoted + ").handle." + op + "("
                   + (op === "write" ? "payload, cb" : op === "call" ? "request, cb" : "cb") + ")"
        return ""
    }
    function copyCode(index, form) {
        const code = codeFor(index, form)
        if (code.length === 0)
            return false
        clipboardHelper.text = code
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        say(qsTr("Copied %1.").arg(code), "", 0)
        return true
    }
    // Both forms, for a client written by hand: "1:0 0x00010000".
    // The row's request in the Encoded wire's bytes (NT-1), for a client
    // written by hand: what the operation is, how many bytes.
    function requestOf(index) {
        if (!index || !index.valid || isGroup(index) || !tree)
            return ""
        return tree.requestHex(index)
    }
    function copyRequest(index) {
        const hex = requestOf(index)
        if (hex.length === 0)
            return false
        clipboardHelper.text = hex
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        say(qsTr("Copied the request, %L1 bytes. Its session and request number are 1; a client sends its own.")
            .arg((hex.length + 1) / 3), "", 0)
        return true
    }
    // The descriptor the IDs are for (NT-1), "" while not connected.
    readonly property string descriptorFingerprint: tree ? tree.fingerprint : ""
    function copyId(index) {
        const info = idOf(index)
        if (!info)
            return false
        // With the descriptor it is for: an ID changes with the device's model.
        const text = info.idText + " " + info.idWire
                     + (typeof info.fingerprint === "string" && info.fingerprint.length > 0
                        ? " descriptor " + info.fingerprint : "")
        clipboardHelper.text = text
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        say(qsTr("Copied the ID %1.").arg(text), "", 0)
        return true
    }
    function copyPath(index) {
        const path = rowPath(index)
        if (path.length === 0)
            return false
        clipboardHelper.text = path
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        say(qsTr("Copied %1.").arg(path), "", 0)
        return true
    }
    function isGroup(index) {
        if (!tree || !searchSource || !index || !index.valid || searchSource.rowCount(index) <= 0)
            return false
        // A query of the tree's own, answered at once during discovery and
        // reset, when the delegates may not have been incubated yet.
        return tree.isGroup(index)
    }
    // The most top-level groups a new descriptor opens with (Miller): with
    // more, every branch stays folded for the user to choose.
    readonly property int openLimit: 7
    function openInitialGroups() {
        if (!openOnLoad)
            return
        // A connected model can reset after this panel was created empty.
        // Materialize its new root rows before inspecting the flattened view.
        endpointTree.forceLayout()
        const tops = endpointTree.rows
        if (tops === 0 || tops > openLimit)
            return
        // One level: each top-level group opens, nothing below it. From the
        // last, so the rows above keep their numbers.
        for (let row = tops - 1; row >= 0; --row)
            if (isGroup(sourceOf(endpointTree.index(row, 0))) && !endpointTree.isExpanded(row))
                endpointTree.expand(row)
        endpointTree.forceLayout()
    }
    // "Show as a picture" was chosen on an array of numbers, or on a number of
    // one: the host shows the array at path, in a TelemetryArrayPanel. The menu
    // has the item only while somebody listens. May still change.
    signal arrayPictureRequested(string path)
    // Opens the actions of one row next to the item it was opened from.
    function openEndpointMenu(index, isEndpoint, anchor, x, y) {
        if (!index || !index.valid || !anchor)
            return false
        endpointMenu.target = index
        endpointMenu.targetIsEndpoint = isEndpoint
        endpointMenu.targetIsGroup = isGroup(index)
        endpointMenu.plans = dropActions ? { watchlist: dropPlanFor(index, "watchlist"), plot: dropPlanFor(index, "plot"),
                                             batch: dropPlanFor(index, "batch") } : ({})
        endpointMenu.arrayPath = endpointMenu.targetIsGroup ? "" : endpointMenu.pictureOf(panel, rowPath(index))
        endpointMenu.returnFocus = panel.Window.activeFocusItem
        const row = endpointMenu.targetRow()
        const kind = row >= 0 ? kindAt(row) : "group"
        // What the device declares of a value; a group, a Command and a
        // Service have none.
        endpointMenu.hasProperties = !!panel.declarations
                                     && kind !== "group" && kind !== "command" && kind !== "service"
        endpointMenu.openAt(anchor, x, y, treeAdapter(shownOf(index), row, index), row)
        return true
    }
    // For a host's Ctrl+K: focus the search, optionally with a query.
    function find(text) {
        if (text !== undefined)
            searchInput.text = String(text)
        searchInput.forceActiveFocus()
        searchInput.selectAll()
    }

    // The tree's rows and the device's: a shown row's index maps to the
    // device's model and back; a row the find leaves out maps to none.
    function sourceOf(shown) {
        return shown && shown.valid ? treeFilter.mapToSource(shown) : treeFilter.mapToSource(treeFilter.index(-1, -1))
    }
    function shownOf(source) {
        return treeFilter.mapFromSource(source && source.valid ? source : treeFilter.index(-1, -1))
    }
    // What a shown row is (the row's kinds); a model without a kind role is
    // worked out as the row does.
    function kindAt(row) {
        const index = endpointTree.index(row, 0)
        const kind = treeFilter.value(index, "kind")
        if (typeof kind === "string" && kind.length > 0)
            return kind
        const endpoint = Boolean(treeFilter.value(index, "isEndpoint"))
        const child = Boolean(treeFilter.value(index, "previewChild"))
        const category = Number(treeFilter.value(index, "category"))
        const type = String(treeFilter.value(index, "typeText") || "")
        return !endpoint && !child ? "group"
            : category === 2 ? "command" : category === 3 ? "service"
            : type.endsWith("]") ? "array" : type.startsWith("struct") ? "struct" : "value"
    }
    function hasChildrenAt(row) {
        return row >= 0 && endpointTree.model.hasChildren(endpointTree.index(row, 0))
    }
    function parentRowOf(row) {
        const depth = endpointTree.depth(row)
        for (let r = row - 1; r >= 0; --r)
            if (endpointTree.depth(r) < depth)
                return r
        return -1
    }
    // Makes a shown row current and brings it into view.
    function setCurrentRow(row) {
        if (row < 0)
            return
        endpointTree.forceLayout()
        if (row >= endpointTree.rows)
            return
        endpointTree.selectionModel.setCurrentIndex(endpointTree.index(row, 0), ItemSelectionModel.NoUpdate)
        endpointTree.positionViewAtRow(row, TableView.Contain)
    }
    // Brings a device row into view: only the path to it opens, nothing
    // closes (design G). current: it becomes the keyboard's row too.
    function reveal(index, current) {
        const shown = shownOf(index)
        if (!shown.valid)
            return false
        endpointTree.expandToIndex(shown)
        endpointTree.forceLayout()
        const row = endpointTree.rowAtIndex(shown)
        if (row < 0)
            return false
        if (current)
            endpointTree.selectionModel.setCurrentIndex(shown, ItemSelectionModel.NoUpdate)
        endpointTree.positionViewAtRow(row, TableView.Contain)
        return true
    }
    // Opens every container under a row (*): a group and every group under
    // it, its Fields folded; a struct or an array Field all its values,
    // within the model's bound of 4,096 rows. A struct or array under a group
    // stays folded, so * on a group never buries the tree in its elements.
    function expandUnder(row) {
        if (row < 0 || row >= endpointTree.rows)
            return
        const kind = kindAt(row)
        if (kind === "struct" || kind === "array") {
            endpointTree.expandRecursively(row, -1)
            return
        }
        if (!hasChildrenAt(row))
            return
        const base = endpointTree.depth(row)
        endpointTree.expand(row)
        endpointTree.forceLayout()
        for (let r = row + 1; ; ++r) {
            if (r >= endpointTree.rows) {
                endpointTree.forceLayout()
                if (r >= endpointTree.rows)
                    break
            }
            if (endpointTree.depth(r) <= base)
                break
            const inner = kindAt(r)
            if (inner === "group" && !endpointTree.isExpanded(r) && hasChildrenAt(r))
                endpointTree.expand(r)
        }
        endpointTree.forceLayout()
    }
    function collapseUnder(row) {
        if (row >= 0 && row < endpointTree.rows)
            endpointTree.collapseRecursively(row)
    }
    // Every branch folded: the top-level groups alone.
    function collapseAll() {
        endpointTree.collapseRecursively()
    }
    // The keys of the tree (design G): true when the key was taken.
    // A value's properties beside its row (VL-3g): what its device declares.
    function showProperties(row) {
        if (row < 0 || !panel.declarations)
            return false
        const cell = endpointTree.itemAtCell(Qt.point(0, row))
        if (!cell || typeof cell.pathText !== "string" || cell.pathText.length === 0 || cell.container)
            return false
        const facts = panel.declarations.properties(cell.pathText)
        facts.typeText = typeof cell.typeText === "string" ? cell.typeText : ""
        facts.accessWords = typeof cell.accessWords === "string" ? cell.accessWords : ""
        facts.beyondWords = cell.outOfRange === true && typeof cell.rangeWords === "string" ? cell.rangeWords : ""
        valueProperties.value = facts
        const at = cell.mapToItem(panel, 0, cell.height)
        // Bound to the popup's own size, which settles only once it has laid
        // out these facts: placed from the previous ones it ran past the edge.
        valueProperties.x = Qt.binding(function() {
            return Math.max(0, Math.min(at.x + Type.indent, panel.width - valueProperties.width))
        })
        valueProperties.y = Qt.binding(function() {
            return Math.max(0, Math.min(at.y, panel.height - valueProperties.height))
        })
        valueProperties.open()
        return true
    }
    ValueProperties {
        id: valueProperties
        onClosedBack: endpointTree.forceActiveFocus()
    }
    // The tree as TreeKeys.js and the row's menu take it: a shown index, its
    // row, and the device's index behind it.
    function treeAdapter(index, row, source) {
        return {
            rows: endpointTree.rows,
            current: row,
            setCurrent: setCurrentRow,
            hasChildren: hasChildrenAt,
            expanded: r => endpointTree.isExpanded(r),
            expand: r => endpointTree.expand(r),
            collapse: r => endpointTree.collapse(r),
            parent: parentRowOf,
            expandUnder: expandUnder,
            collapseUnder: collapseUnder,
            activate: r => {
                if (kindAt(r) === "group" && hasChildrenAt(r))
                    return false
                requestSelection(source)
                return true
            },
            openMenu: r => {
                // A row scrolled out of view has no delegate until shown.
                let cell = endpointTree.itemAtIndex(index)
                if (!cell) {
                    endpointTree.positionViewAtIndex(index, TableView.Contain)
                    endpointTree.forceLayout()
                    cell = endpointTree.itemAtIndex(index)
                }
                return !!cell && openEndpointMenu(source, cell.isEndpoint, cell)
            },
            copyPath: r => source.valid && copyPath(source),
            properties: showProperties,
            collapseAll: collapseAll
        }
    }
    function treeKey(event) {
        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        const alt = (event.modifiers & Qt.AltModifier) !== 0
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0
        const plain = !ctrl && !alt
        // Ctrl+F finds, as in the file views; a host's Ctrl+K too.
        if (event.key === Qt.Key_F && ctrl) {
            find()
            return true
        }
        // F3 and Shift+F3 step through the matches from the tree.
        if (event.key === Qt.Key_F3 && plain)
            return stepFind(shift ? -1 : 1)
        // Home and End go to rows that may not be laid out yet.
        if (event.key === Qt.Key_Home || event.key === Qt.Key_End)
            endpointTree.forceLayout()
        const index = endpointTree.selectionModel.currentIndex
        const row = index.valid ? endpointTree.rowAtIndex(index) : -1
        const source = sourceOf(index)
        // The keys every tree shares (TreeKeys.js): Home and End; Right opens,
        // then steps in, Left folds, then steps out; "*" and "-" open and fold
        // everything under the row; Enter on a group folds it, on a Field, a
        // Command or a Service opens Details; Ctrl+C and Alt+Shift+C copy the
        // path, as values.bin copies its rows; the Menu key or Shift+F10 opens
        // the row's actions; Alt+Enter its properties.
        if (TreeKeys.handle(event, treeAdapter(index, row, source)))
            return true
        if (row < 0)
            return false
        // Shift+Up and Shift+Down extend the picked rows; Ctrl+Space picks
        // or lets go of the current one (16.2).
        if ((event.key === Qt.Key_Up || event.key === Qt.Key_Down) && shift && !ctrl && !alt) {
            const next = event.key === Qt.Key_Up ? row - 1 : row + 1
            if (next < 0 || next >= endpointTree.rows)
                return true
            if (!pickAnchor || !pickAnchor.valid)
                pickAnchor = source
            setCurrentRow(next)
            pickRange(sourceOf(endpointTree.index(next, 0)))
            return true
        }
        if (event.key === Qt.Key_Space && ctrl && !alt) {
            pickToggle(source)
            return true
        }
        // Ctrl+P plots the picked rows' values, Ctrl+B adds them to the
        // Batch, as a drop on each does (16.4).
        if (event.key === Qt.Key_P && ctrl && !alt && !shift)
            return plotPicked(source)
        if (event.key === Qt.Key_B && ctrl && !alt && !shift)
            return batchPicked(source)
        // Several rows picked: Space acts on all of them, as a drop does.
        if (event.key === Qt.Key_Space && plain && watchApi && pickedCount > 1 && isPicked(source, pickRevision))
            return watchPicked(source)
        // Space watches the current row, as its box does.
        if (event.key === Qt.Key_Space && plain) {
            if (watchApi) {
                if (stateOf(source, watchRevision) >= 0) {
                    toggleWatch(source)
                    return true
                }
                const refusal = refusalOf(source, watchRevision)
                if (refusal.length > 0) {
                    say(refusal, refusal, false)
                    return true
                }
            } else if (canMarkWatch(source)) {
                toggleWatchMark(source)
                return true
            }
        }
        return false
    }

    // Find (design G1, the review's 14.1): the tree filtered in place - the
    // matches and their parents, the parents open, the matches folded - and
    // Enter stepping through them. Groups, Fields, Commands and Services are
    // found by name, by path ("/" and "." one separator, the segments in
    // order with gaps: "harm/H3") or by a named type; the values inside a
    // Field are not. The kinds filter narrows it in place, with or without text.
    // What the tree is filtered by: the field's text.
    property string findText: ""
    // The kinds shown (TreeFilter's bits: Fields 1, Commands 2, Services 4);
    // 0 shows every kind.
    property int kindsShown: 0
    readonly property bool kindsOn: kindsShown !== 0 && kindsShown !== 7
    readonly property bool finding: findText.length > 0 || kindsOn
    readonly property int findCount: treeFilter.count
    // The match made current last by Enter or F3, from 0; -1 before any.
    property int findStep: -1
    // "Commands only", "Fields and Services only": what the funnel shows.
    readonly property string kindsWords: {
        const names = []
        if (kindsShown & 1) names.push(qsTr("Fields"))
        if (kindsShown & 2) names.push(qsTr("Commands"))
        if (kindsShown & 4) names.push(qsTr("Services"))
        return !kindsOn ? "" : names.length === 1 ? qsTr("%1 only").arg(names[0])
                                               : qsTr("%1 and %2 only").arg(names[0]).arg(names[1])
    }
    readonly property string matchWords: findCount === 0 && findText.length > 0 ? qsTr("Nothing matches “%1”.").arg(searchInput.text.trim())
        : findCount === 0 ? qsTr("No matches")
        : findStep >= 0 && findStep < findCount ? qsTr("%L1 of %L2 matches").arg(findStep + 1).arg(findCount)
        : findCount === 1 ? qsTr("1 match") : qsTr("%L1 matches").arg(findCount)
    readonly property string findStatus: !finding ? ""
        : kindsOn ? qsTr("%1 · %2").arg(kindsWords).arg(matchWords) : matchWords
    onFindCountChanged: if (findStep >= findCount) findStep = -1
    // A kind on or off; all three on is the tree unfiltered.
    function toggleKind(bit) {
        const next = (kindsOn ? kindsShown : 0) ^ bit
        kindsShown = next === 7 ? 0 : next
    }
    onKindsShownChanged: {
        const was = treeFilter.active
        if (!was && kindsOn)
            snapshotFolds()
        const kept = was && !kindsOn && findText.length === 0
                     ? treeFilter.namePath(endpointTree.selectionModel.currentIndex) : ""
        findStep = -1
        treeFilter.kinds = kindsShown
        if (treeFilter.active) {
            showFound()
            return
        }
        endFiltering(kept)
    }
    function applyFind() {
        findTimer.stop()
        const needle = searchInput.text.trim()
        if (needle === findText)
            return
        const was = treeFilter.active
        if (needle.length > 0 && !was)
            snapshotFolds()
        // The row the keyboard is on, kept through the end of a find.
        const kept = was && needle.length === 0 && !kindsOn ? treeFilter.namePath(endpointTree.selectionModel.currentIndex) : ""
        findStep = -1
        findText = needle
        treeFilter.setText(needle)
        if (treeFilter.active) {
            showFound()
            return
        }
        endFiltering(kept)
    }
    // The tree unfiltered again: what was open before the find, then the
    // path to the row the keyboard was on (kept), which stays current and in view.
    function endFiltering(kept) {
        const memory = foldMemory[descriptorKey]
        restoreFolds(memory ? memory.open : [], true)
        // A descriptor that came during the find opens as a new one does.
        if (!memory)
            openInitialGroups()
        if (kept.length > 0)
            revealKey(kept, true)
        snapshotFolds()
    }
    // The matches' parents open, the matches folded.
    function showFound() {
        let matchDepth = -1
        for (let row = 0; ; ++row) {
            if (row >= endpointTree.rows) {
                endpointTree.forceLayout()
                if (row >= endpointTree.rows)
                    break
            }
            const depth = endpointTree.depth(row)
            if (matchDepth >= 0 && depth > matchDepth)
                continue
            matchDepth = -1
            if (treeFilter.matches(endpointTree.index(row, 0))) {
                matchDepth = depth
                if (endpointTree.isExpanded(row))
                    endpointTree.collapse(row)
            } else if (!endpointTree.isExpanded(row) && hasChildrenAt(row)) {
                endpointTree.expand(row)
            }
        }
        endpointTree.forceLayout()
    }
    // The next (1) or the previous (-1) match becomes current and selected,
    // in view, wrapping; Details shows it. False with nothing to step to.
    function stepFind(delta) {
        if (findTimer.running || searchInput.text.trim() !== findText)
            applyFind()
        if (!finding)
            return false
        const list = treeFilter.found()
        if (list.length === 0)
            return false
        findStep = findStep < 0 ? (delta > 0 ? 0 : list.length - 1)
                                : (findStep + delta + list.length) % list.length
        const shown = list[findStep]
        // A match under a branch folded since, or rows come after the find.
        endpointTree.expandToIndex(shown)
        endpointTree.forceLayout()
        const row = endpointTree.rowAtIndex(shown)
        if (row < 0)
            return false
        setCurrentRow(row)
        const kind = kindAt(row)
        if (kind !== "group")
            requestSelection(sourceOf(shown))
        return true
    }

    // What is open survives a reconnect (design G): the open branches of
    // each descriptor seen in this session, by the names from the root
    // ("device/Config"), and the keyboard's row. A descriptor is told by its
    // top-level groups' names and their rows'. A descriptor never seen opens
    // as openOnLoad says; one seen before opens as it was left. A find's own
    // opening is never kept.
    property var foldMemory: ({})
    property string descriptorKey: ""
    property bool foldBusy: false
    function identityOf() {
        const source = treeFilter.sourceModel
        if (!source)
            return ""
        const parts = []
        for (let r = 0; r < source.rowCount(); ++r) {
            const top = source.index(r, 0)
            const names = []
            for (let c = 0; c < source.rowCount(top) && c < 1024; ++c)
                names.push(treeFilter.nameOf(source.index(c, 0, top)))
            parts.push(treeFilter.nameOf(top) + ":" + names.join(","))
        }
        return parts.join(";")
    }
    // The device's row at such a path: the device's model finds its own;
    // any other through the filter, by names.
    function sourceAtKey(key) {
        if (!tree || !treeFilter.sourceModel || key.length === 0)
            return treeFilter.mapToSource(treeFilter.index(-1, -1))
        return tree.indexOfPath(key)
    }
    function revealKey(key, current) {
        const index = sourceAtKey(key)
        return index && index.valid ? reveal(index, current) : false
    }
    // Records what is open now: every open branch shown, and those kept under
    // a folded one (the tree opens them again with it).
    function snapshotFolds() {
        snapshotTimer.stop()
        if (finding || foldBusy || descriptorKey.length === 0)
            return
        const memory = foldMemory[descriptorKey] || { open: [], current: "" }
        endpointTree.forceLayout()
        const open = []
        const shown = {}
        for (let row = 0; row < endpointTree.rows; ++row) {
            const key = treeFilter.namePath(endpointTree.index(row, 0))
            shown[key] = true
            if (endpointTree.isExpanded(row))
                open.push(key)
        }
        for (const key of memory.open)
            if (!shown[key])
                open.push(key)
        memory.open = open
        foldMemory[descriptorKey] = memory
    }
    // A recursive fold forgets everything under the row; folding all, all.
    function forgetUnder(row) {
        const memory = foldMemory[descriptorKey]
        if (finding || foldBusy || !memory)
            return
        if (row < 0) {
            memory.open = []
            return
        }
        const key = treeFilter.namePath(endpointTree.index(row, 0))
        memory.open = memory.open.filter(function(item) { return item !== key && !item.startsWith(key + "/") })
    }
    function noteCurrent() {
        const memory = foldMemory[descriptorKey]
        const key = treeFilter.namePath(endpointTree.selectionModel.currentIndex)
        // A current row lost to a reset or a find is not the user's choice.
        if (foldBusy || descriptorKey.length === 0 || key.length === 0)
            return
        if (memory)
            memory.current = key
        else
            foldMemory[descriptorKey] = { open: [], current: key }
    }
    // Opens the branches at keys, shallowest first; collapse: fold all first.
    function restoreFolds(keys, collapse) {
        foldBusy = true
        if (collapse)
            endpointTree.collapseRecursively()
        const sorted = keys.slice().sort(function(a, b) { return a.split("/").length - b.split("/").length })
        for (const key of sorted) {
            const shown = shownOf(sourceAtKey(key))
            const row = shown.valid ? endpointTree.rowAtIndex(shown) : -1
            if (row >= 0 && !endpointTree.isExpanded(row))
                endpointTree.expand(row)
        }
        endpointTree.forceLayout()
        foldBusy = false
    }
    // After the model is made anew (a connect, a reconnect) or at the start.
    function afterReset() {
        endpointTree.forceLayout()
        walkDeepest()
        descriptorKey = identityOf()
        if (descriptorKey.length === 0)
            return
        if (finding) {
            showFound()
            return
        }
        const memory = foldMemory[descriptorKey]
        if (memory) {
            restoreFolds(memory.open, false)
            if (memory.current.length > 0)
                revealKey(memory.current, true)
        } else {
            openInitialGroups()
        }
        const selected = panel.selectedEndpointIndex
        if (selected && selected.valid && !selectionStale)
            reveal(selected, !memory || memory.current.length === 0)
        snapshotFolds()
    }
    // A provider's selection made before the model was reset: an index into
    // rows that are gone, never mapped (a plain index of a deleted row reads
    // freed memory). It is fresh again when the provider selects anew.
    property bool selectionStale: false

    // The current branch's guide (design E): the current row if it is an open
    // branch, else its parent; the rows below it at that level.
    property int guideLevel: -1
    property int guideFrom: 0
    property int guideTo: -1
    function updateGuides() {
        const index = endpointTree.selectionModel.currentIndex
        const span = TreeBranch.span(endpointTree, index.valid ? endpointTree.rowAtIndex(index) : -1,
                                     row => hasChildrenAt(row), row => parentRowOf(row))
        guideLevel = span ? span.level : -1
        guideFrom = span ? span.from : 0
        guideTo = span ? span.to : -1
    }

    // The context line (the review's 14.1, the kinds design's sticky
    // headers): the path of the group the top row in view belongs to, laid
    // over the tree under its header once the tree is scrolled - the group's
    // own row is then at or above the line, which stands for it. It never
    // covers the current row. A click on a segment makes that group current;
    // Left reaches it from the keyboard.
    property string contextPath: ""
    function groupPathAt(row) {
        const index = endpointTree.index(row, 0)
        const path = treeFilter.value(index, "path")
        return typeof path === "string" && path.length > 0 ? path
            : treeFilter.namePath(index).split("/").map(function(name) { return name.replace(/([\/.\[\]\\])/g, "\\$1") }).join("/")
    }
    function updateContext() {
        const rh = Type.rowHeight
        const rows = endpointTree.rows
        const y = endpointTree.contentY
        if (rows === 0 || y <= 0.5) {
            contextPath = ""
            return
        }
        // The first row below the line, and the group it belongs to.
        const top = Math.min(rows - 1, Math.floor((y + rh) / rh))
        let group = -1
        for (let r = parentRowOf(top); r >= 0; r = parentRowOf(r))
            if (kindAt(r) === "group") {
                group = r
                break
            }
        const index = endpointTree.selectionModel.currentIndex
        const current = index.valid ? endpointTree.rowAtIndex(index) : -1
        const coversCurrent = current >= 0 && current * rh < y + rh && (current + 1) * rh > y
        contextPath = group >= 0 && !coversCurrent ? groupPathAt(group) : ""
    }
    // Makes a group current and shows it: a context line's or a breadcrumb's
    // segment, by the group's path in the one grammar.
    function revealGroupPath(path) {
        if (!tree || !treeFilter.sourceModel || path.length === 0)
            return false
        const index = tree.indexOfGroupPath(path)
        return index && index.valid ? reveal(index, true) : false
    }
    Timer { id: contextTimer; interval: 0; onTriggered: panel.updateContext() }
    // The device's totals of each kind for the funnel's menu; -1 unknown.
    function kindTotal(bit) {
        if (!tree)
            return -1
        return bit === 1 ? tree.fieldTotal : bit === 2 ? tree.commandTotal : tree.serviceTotal
    }
    // A provider may ask every tree to show a group (Details' breadcrumb).
    Connections {
        target: panel.tree
        function onRevealGroupRequested(path) { panel.revealGroupPath(path) }
    }

    onProviderChanged: { clearPreviews(); clearWatchMarks() }
    onWatchChanged: clearWatchMarks()
    onTreeChanged: { clearPreviews(); clearWatchMarks() }
    onSearchSourceChanged: { clearPreviews(); clearWatchMarks(); afterResetTimer.restart() }
    // A selection made elsewhere (the Watchlist, the Batch, a host's search)
    // is brought into view, and the keyboard's row follows it.
    onSelectedEndpointIndexChanged: {
        selectionStale = false
        revealSelection.restart()
    }
    Timer {
        id: revealSelection
        interval: 0
        onTriggered: {
            const index = panel.selectedEndpointIndex
            if (index && index.valid && !panel.selectionStale)
                panel.reveal(index, true)
        }
    }
    TreeFilter {
        id: treeFilter
        objectName: "endpointTreeFilter"
        sourceModel: panel.searchSource ? panel.searchSource : null
    }
    DelegateModel {
        id: nameModel
        model: panel.searchSource
        delegate: Item {}
    }
    // A host waits for the menu's focus restoration before asking for input.
    readonly property bool contextMenuVisible: endpointMenu.visible
    // Borrowed pre-menu origin; a host can preserve it before Popup.Window
    // changes native focus. It becomes null when the menu finishes closing.
    readonly property Item contextMenuReturnFocus: endpointMenu.returnFocus
    RowMenu {
        id: endpointMenu
        objectName: "endpointContextMenu"
        property var target
        property bool targetIsEndpoint: false
        property bool targetIsGroup: false
        // What each drop would do with the picked rows, made at the popup.
        property var plans: ({})
        // The array of numbers the row is, or is in; "" with none.
        property string arrayPath: ""
        // Qt 6.4 does not hand focus back when a Menu closes; the keyboard
        // returns to whatever had it when the menu opened.
        property Item returnFocus: null
        // The menu's row in the tree, or -1.
        function targetRow() {
            const target = panel.menuTarget()
            const shown = target ? panel.shownOf(target) : null
            return shown && shown.valid ? endpointTree.rowAtIndex(shown) : -1
        }
        propertiesName: "endpointMenuProperties"
        onPropertiesRequested: panel.showProperties(targetRow())
        onClosed: {
            const item = returnFocus
            returnFocus = null
            if (item && item.visible && !item.activeFocus)
                item.forceActiveFocus()
        }
        // The drops from the keyboard (16.4): each counted before Enter, on
        // the picked rows. A refused one stays enabled and says why. The first
        // also stops watching, so Watch below is for a provider without them.
        RowMenuItem {
            objectName: "endpointMenuDropWatch"
            offered: panel.dropActions
            text: panel.actionText(endpointMenu.plans.watchlist, "watchlist") + "\t" + qsTr("Space")
            onTriggered: { const target = panel.menuTarget(); if (target) panel.watchPicked(target) }
        }
        RowMenuItem {
            objectName: "endpointMenuWatch"
            // A Field or a value inside one: what its box watches.
            readonly property int boxState: panel.watchApi && endpointMenu.target && !endpointMenu.targetIsGroup
                                            ? panel.stateOf(endpointMenu.target, panel.watchRevision) : -1
            offered: !panel.dropActions && !endpointMenu.targetIsGroup
            text: boxState === Qt.Checked ? qsTr("Stop watching") : qsTr("Watch")
            able: !panel.watchLocked &&
                  (panel.watchApi ? boxState >= 0 : panel.canMarkWatch(endpointMenu.target))
            onTriggered: {
                const target = panel.menuTarget()
                if (target && panel.watchApi)
                    panel.toggleWatch(target)
                else if (target)
                    panel.watchIndex(target)
            }
        }
        RowMenuItem {
            objectName: "endpointMenuWatchGroup"
            readonly property int boxState: panel.watchApi && endpointMenu.targetIsGroup
                                            ? panel.stateOf(endpointMenu.target, panel.watchRevision) : -1
            offered: !panel.dropActions && endpointMenu.targetIsGroup
            text: !panel.watchApi ? qsTr("Watch this group")
                : boxState === Qt.Checked ? qsTr("Stop watching group") : qsTr("Watch all in group")
            able: panel.bulkWatchAvailable && !panel.watchLocked && (!panel.watchApi || boxState >= 0)
            onTriggered: {
                const target = panel.menuTarget()
                if (target && panel.watchApi)
                    panel.toggleWatch(target)
                else if (target)
                    panel.watchGroup(target)
            }
        }
        RowMenuItem {
            objectName: "endpointMenuDropPlot"
            offered: panel.dropActions
            text: panel.actionText(endpointMenu.plans.plot, "plot") + "\t" + qsTr("Ctrl+P")
            onTriggered: { const target = panel.menuTarget(); if (target) panel.plotPicked(target) }
        }
        RowMenuItem {
            objectName: "endpointMenuDropBatch"
            offered: panel.dropActions
            text: panel.actionText(endpointMenu.plans.batch, "batch") + "\t" + qsTr("Ctrl+B")
            onTriggered: { const target = panel.menuTarget(); if (target) panel.batchPicked(target) }
        }
        RowMenuItem {
            objectName: "endpointMenuWatchAll"
            offered: !panel.dropActions || endpointMenu.targetIsGroup
            text: qsTr("Watch all Fields")
            able: panel.bulkWatchAvailable && !panel.watchLocked
            onTriggered: panel.watchAll()
        }
        RowMenuItem {
            objectName: "endpointMenuPicture"
            offered: endpointMenu.arrayPath.length > 0
            text: qsTr("Show as a picture")
            onTriggered: panel.arrayPictureRequested(endpointMenu.arrayPath)
        }
        RowMenuItem {
            objectName: "endpointMenuDetails"
            offered: !endpointMenu.targetIsGroup
            text: qsTr("Show details") + "\t" + qsTr("Enter")
            able: endpointMenu.targetIsEndpoint
            onTriggered: { const target = panel.menuTarget(); if (target) panel.requestSelection(target) }
        }
        RowMenuSeparator {}
        RowMenuItem {
            objectName: "endpointMenuCopyPath"
            text: qsTr("Copy path") + "\t" + qsTr("Alt+Shift+C")
            onTriggered: { const target = panel.menuTarget(); if (target) panel.copyPath(target) }
        }
        RowMenuItem {
            objectName: "endpointMenuCopyId"
            offered: !endpointMenu.targetIsGroup
            text: qsTr("Copy ID")
            able: endpointMenu.targetIsEndpoint && panel.idOf(panel.menuTarget()) !== null
            onTriggered: { const target = panel.menuTarget(); if (target) panel.copyId(target) }
        }
        Menu {
            id: copyCodeMenu
            objectName: "endpointMenuCopyCode"
            readonly property bool offered: endpointMenu.target !== undefined && !endpointMenu.targetIsGroup
            title: qsTr("Copy as code")
            enabled: offered
            MenuItem {
                objectName: "endpointMenuCode_device"
                text: qsTr("Device (C++)")
                enabled: panel.codeFor(panel.menuTarget(), "device").length > 0
                onTriggered: { const target = panel.menuTarget(); if (target) panel.copyCode(target, "device") }
            }
            MenuItem {
                objectName: "endpointMenuCode_static"
                text: qsTr("Static client (C++)")
                enabled: panel.codeFor(panel.menuTarget(), "static").length > 0
                onTriggered: { const target = panel.menuTarget(); if (target) panel.copyCode(target, "static") }
            }
            MenuItem {
                objectName: "endpointMenuCode_typescript"
                text: qsTr("Static client (TypeScript)")
                enabled: panel.codeFor(panel.menuTarget(), "typescript").length > 0
                onTriggered: { const target = panel.menuTarget(); if (target) panel.copyCode(target, "typescript") }
            }
            MenuItem {
                objectName: "endpointMenuCode_dynamic"
                text: qsTr("Dynamic client (C++)")
                enabled: panel.codeFor(panel.menuTarget(), "dynamic").length > 0
                onTriggered: { const target = panel.menuTarget(); if (target) panel.copyCode(target, "dynamic") }
            }
        }
        RowMenuItem {
            objectName: "endpointMenuCopyRequest"
            offered: !endpointMenu.targetIsGroup
            text: qsTr("Copy as request")
            able: endpointMenu.targetIsEndpoint && panel.requestOf(panel.menuTarget()).length > 0
            onTriggered: { const target = panel.menuTarget(); if (target) panel.copyRequest(target) }
        }
        // What the device's Modbus map serves under this row, saved for
        // whoever configures the SCADA (MB-1c). Only when the device
        // publishes a map; a row it serves nothing under says so.
        RowMenuSeparator {}
        RowMenuItem {
            objectName: "endpointMenuExportModbus"
            readonly property string scope: endpointMenu.target ? panel.rowPath(endpointMenu.target) : ""
            readonly property int count: panel.modbusMapKnown && scope.length > 0 ? panel.modbusMap.values(scope) : 0
            offered: panel.modbusMapKnown
            text: qsTr("Export Modbus Map of \"%1\"…").arg(scope)
            able: count > 0
            onTriggered: panel.exportModbus(scope)
        }
    }
    // Whether the device publishes a Modbus map the provider can read (MB-1c).
    readonly property bool modbusMapKnown: !!modbusMap && modbusMap.state === "known"
    // Opens the export of what the map serves under scope ("" the whole
    // device). The dialog is made the first time, never for a tree that does
    // not export.
    function exportModbus(scope) {
        modbusExport.active = true
        if (modbusExport.item)
            modbusExport.item.exportTo(scope)
        return modbusExport.item !== null
    }
    Loader {
        id: modbusExport
        active: false
        sourceComponent: ModbusExportDialog {
            modbusMap: panel.modbusMap
            onExported: function(result) {
                if (result.saved === true)
                    panel.say(qsTr("Saved %1 Modbus values to %2.").arg(result.values).arg(result.path), "", 0)
            }
        }
    }
    // The drag's badge (16.3), made at each press outside the view and
    // carried as an image.
    DragBadge {
        id: dragBadge
        x: -width - 1000
        y: 0
        z: -1
    }
    // Typing settles before the tree is filtered.
    Timer { id: findTimer; interval: 50; onTriggered: panel.applyFind() }
    Timer { id: snapshotTimer; interval: 0; onTriggered: panel.snapshotFolds() }
    Timer { id: guideTimer; interval: 0; onTriggered: panel.updateGuides() }
    // Demand publication is cheap metadata work; the provider schedules I/O.
    Timer {
        id: previewDemandTimer
        objectName: "endpointPreviewDemandTimer"
        interval: 250
        repeat: true
        running: panel.previewDemandActive
        onTriggered: panel.updatePreviewDemand()
    }
    // The docks' surface, as descriptor.bin's; a host may set its own.
    baseFill: Theme.surfaceWindow
    // A card on its own; inside a dock, which titles and frames it, a plain
    // surface edge to edge.
    property bool framed: true
    // Whether a new tree opens its Fields as it arrives; a program that leaves
    // every branch for the user to open sets it false. A descriptor seen
    // before in this session opens as it was left instead.
    property bool openOnLoad: true
    padding: framed ? 12 : Type.padding
    background: Rectangle { objectName: "endpointTreePanelBackground"; color: panel.palette.base; radius: panel.framed ? 10 : 0 }
    ColumnLayout {
        anchors.fill: parent
        spacing: Type.spacing
        // Qt Quick has no clipboard API; a hidden editor copies its selection.
        // Inside the layout so the Pane still sizes itself from one child.
        TextEdit { id: clipboardHelper; visible: false; textFormat: TextEdit.PlainText }
        RowLayout {
            Layout.fillWidth: true
            visible: panel.bulkWatchAvailable && panel.watchMarks.length > 0
            Button {
                objectName: "endpointAddSelectedWatches"
                text: qsTr("Add %1").arg(panel.watchMarks.length)
                enabled: panel.watchMarks.length > 0 && !panel.watchLocked
                onClicked: panel.addMarkedWatches()
                Accessible.name: qsTr("Add selected fields to Watchlist")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Add selected scalar and enum fields to Watchlist; unsupported fields are skipped.")
            }
            ToolButton {
                objectName: "endpointClearWatchSelection"
                text: qsTr("Clear")
                onClicked: panel.clearWatchMarks()
                Accessible.name: qsTr("Clear selected Watchlist fields")
            }
        }
        // Nothing to find before the tree has rows: the empty text says why.
        RowLayout {
            Layout.fillWidth: true
            visible: endpointTree.rows > 0 || searchInput.text.length > 0 || panel.kindsOn
            spacing: Type.spacing
            TextField {
                id: searchInput
                objectName: "endpointSearch"
                Accessible.name: qsTr("Find in the device tree")
                Layout.fillWidth: true
                placeholderText: qsTr("Find by name, path or type (Ctrl+F)")
                maximumLength: 256
                // Room for the clear button inside the field.
                rightPadding: searchClear.visible ? searchClear.width + 4 : leftPadding
                onTextChanged: findTimer.restart()
                // Esc clears the find: the tree as it was, the current row kept.
                Keys.onEscapePressed: function(event) {
                    if (text.length === 0)
                        return
                    clear()
                    panel.applyFind()
                    event.accepted = true
                }
                // Enter steps to the next match, Shift+Enter to the previous;
                // with nothing to step to, the key goes on to the host (a
                // default button). Space or a row's box watches.
                Keys.onReturnPressed: function(event) {
                    event.accepted = panel.stepFind((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                }
                Keys.onEnterPressed: function(event) {
                    event.accepted = panel.stepFind((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                }
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_F3)
                        event.accepted = panel.stepFind((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                }
                // Down moves into the tree, at the current match.
                Keys.onDownPressed: function(event) {
                    if (findTimer.running)
                        panel.applyFind()
                    if (panel.finding && panel.findCount > 0) {
                        const list = treeFilter.found()
                        const shown = list[Math.max(0, Math.min(panel.findStep, list.length - 1))]
                        const row = shown ? endpointTree.rowAtIndex(shown) : -1
                        if (row >= 0)
                            panel.setCurrentRow(row)
                    }
                    if (endpointTree.visible)
                        endpointTree.forceActiveFocus()
                    event.accepted = true
                }
                ToolButton {
                    id: searchClear
                    objectName: "endpointSearchClear"
                    anchors.right: parent.right
                    anchors.rightMargin: 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: height
                    height: parent.height - 6
                    visible: searchInput.text.length > 0
                    focusPolicy: Qt.NoFocus
                    text: "✕"
                    onClicked: { searchInput.clear(); panel.applyFind(); searchInput.forceActiveFocus() }
                    Accessible.name: qsTr("Clear the search")
                }
            }
            // The kinds filter (the review's 14.1): one Tab stop after the
            // find field. Its menu holds the device's totals the category
            // rows used to show; a kind chosen narrows the tree in place, as
            // find does, and with it.
            IconToolButton {
                id: kindsButton
                objectName: "endpointKindsFilter"
                iconName: "filter"
                switchedOn: panel.kindsOn
                text: panel.kindsOn ? qsTr("Kinds shown: %1").arg(panel.kindsWords) : qsTr("Show only some kinds")
                onClicked: kindsMenu.open()
                Accessible.role: Accessible.ButtonMenu
                Menu {
                    id: kindsMenu
                    objectName: "endpointKindsMenu"
                    y: kindsButton.height
                    KindsMenuItem { objectName: "endpointKindsFields"; word: qsTr("Fields"); total: panel.kindTotal(1)
                                    checked: panel.kindsOn && (panel.kindsShown & 1) !== 0; onTriggered: panel.toggleKind(1) }
                    KindsMenuItem { objectName: "endpointKindsCommands"; word: qsTr("Commands"); total: panel.kindTotal(2)
                                    checked: panel.kindsOn && (panel.kindsShown & 2) !== 0; onTriggered: panel.toggleKind(2) }
                    KindsMenuItem { objectName: "endpointKindsServices"; word: qsTr("Services"); total: panel.kindTotal(4)
                                    checked: panel.kindsOn && (panel.kindsShown & 4) !== 0; onTriggered: panel.toggleKind(4) }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "endpointKindsAll"
                        text: qsTr("Show all")
                        enabled: panel.kindsOn
                        onTriggered: panel.kindsShown = 0
                    }
                }
            }
            // Values: off | Every 1 s | Every 2 s | Every 5 s | Read now (PV-2).
            Button {
                id: previewToggle
                objectName: "endpointPreviewValues"
                visible: panel.previewsSupported
                flat: true
                text: panel.previewValues ? qsTr("Values: every %1").arg(panel.previewIntervalText(panel.previewInterval))
                                          : qsTr("Values: off")
                onClicked: previewMenu.open()
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: text
                Accessible.description: panel.previewValues
                    ? qsTr("Reads the Fields in view together every %1, after the Watchlist and your own reads. Doesn't change the Watchlist.")
                          .arg(panel.previewIntervalText(panel.previewInterval))
                    : qsTr("Fields in view show no values. Choose how often to read them together; the Watchlist is not changed.")
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: Accessible.description
                Menu {
                    id: previewMenu
                    objectName: "endpointPreviewMenu"
                    y: previewToggle.height
                    MenuItem {
                        objectName: "endpointPreviewOff"
                        text: qsTr("Off")
                        checkable: true
                        checked: !panel.previewValues
                        onTriggered: panel.previewValues = false
                    }
                    PreviewEvery { ms: 1000 }
                    PreviewEvery { ms: 2000 }
                    PreviewEvery { ms: 5000 }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "endpointPreviewReadNow"
                        text: qsTr("Read now")
                        enabled: panel.previewValues && !!panel.previews
                        onTriggered: if (panel.previews) panel.previews.readNow()
                    }
                }
            }
        }
        // What the find found: "4 matches", "2 of 4 matches"; nothing found
        // says so and offers the way back (family A11).
        RowLayout {
            Layout.fillWidth: true
            visible: panel.finding
            spacing: Type.spacing
            Label {
                objectName: "endpointSearchStatus"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pointSize: Type.caption
                // Secondary text; a host's own palette text where it set one.
                color: Theme.textSecondary
                Component.onCompleted: color = Qt.binding(() => Qt.colorEqual(panel.palette.text, Theme.textPrimary)
                                                          ? Theme.textSecondary : panel.palette.text)
                text: panel.findStatus
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            LinkButton {
                objectName: "endpointSearchClearLink"
                visible: panel.finding && panel.findCount === 0
                text: qsTr("Clear the search")
                font.pointSize: Type.caption
                // The way back is the whole tree: the text and the kinds.
                onClicked: { searchInput.clear(); panel.kindsShown = 0; panel.applyFind(); searchInput.forceActiveFocus() }
            }
        }
        // The one that is nearest, for a name that was typed in haste: a press finds that one.
        LinkButton {
            objectName: "endpointSearchSimilar"
            readonly property string path: nearest.similar && nearest.total > 0 ? nearest.get(0).path : ""
            visible: path.length > 0
            Layout.maximumWidth: parent.width
            Layout.leftMargin: -leftPadding
            text: qsTr("Similar: %1").arg(path)
            font.pointSize: Type.caption
            onClicked: { searchInput.text = path; panel.applyFind(); searchInput.forceActiveFocus() }
            PathCompletion {
                id: nearest
                source: panel.provider instanceof QtObject ? panel.provider : null
                target: PathCompletion.Batch
                text: panel.findCount === 0 && !panel.kindsOn ? panel.findText : ""
            }
        }
        Item {
            objectName: "endpointColumnHeaders"
            z: 1 // the resize guide lies over the rows
            visible: endpointTree.rows > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Type.rowHeight
            component ColumnTitle: Label {
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                Accessible.role: Accessible.ColumnHeader
                Accessible.name: text
            }
            ColumnTitle {
                objectName: "endpointColumnHeader_0"
                x: Type.padding
                width: Math.max(0, panel.groupLeft - panel.columnGap - x)
                text: panel.columnTitles[0]
            }
            ColumnTitle {
                objectName: "endpointColumnHeader_1"
                visible: panel.valueColumn > 0
                x: panel.valueLeft
                width: panel.valueColumn
                horizontalAlignment: Text.AlignRight
                text: panel.columnTitles[1]
            }
            ColumnTitle {
                objectName: "endpointColumnHeader_2"
                visible: panel.typeColumn > 0
                x: panel.typeLeft
                width: panel.typeColumn
                text: panel.columnTitles[2]
                // Where the scopes went, and how to see one (14.2).
                Accessible.description: panel.typeScopesCut ? typeTitleTip.text : ""
                HoverHandler { id: typeTitleHover }
                PlainToolTip {
                    id: typeTitleTip
                    objectName: "endpointTypeHeaderToolTip"
                    visible: typeTitleHover.hovered && panel.typeScopesCut
                    text: qsTr("Scopes are hidden for room; hover a type for its full name.")
                    delay: 700
                }
            }
            ColumnTitle {
                objectName: "endpointColumnHeader_id"
                visible: panel.idColumn > 0
                x: panel.idLeft
                width: panel.idColumn
                horizontalAlignment: Text.AlignRight
                font.family: Type.fixedFamily
                text: qsTr("ID")
                HoverHandler { id: idTitleHover }
                PlainToolTip {
                    visible: idTitleHover.hovered
                    text: qsTr("The ID a client sends: group:entry, a group's number on its row. It changes when the device's model changes.")
                    delay: 700
                }
            }
            ColumnTitle {
                objectName: "endpointColumnHeader_3"
                visible: panel.accessColumn > 0
                x: panel.accessLeft
                width: panel.accessColumn
                font.family: Type.fixedFamily
                text: panel.columnTitles[3]
                Accessible.name: qsTr("Access")
                HoverHandler { id: accessTitleHover }
                PlainToolTip { visible: accessTitleHover.hovered; text: qsTr("Access: r can be read, w can be written"); delay: 700 }
            }
            // CO-1: drag a gap to size a column, a title to move it, right-click
            // for the columns (the ID column among them, NT-1); one Tab stop.
            ColumnHeader {
                id: columnHeader
                objectName: "endpointColumnHeader"
                anchors.fill: parent
                layout: columnLayout
                cells: panel.columnCells
                gap: panel.columnGap
                guideHeight: endpointTree.height
                fromRight: true
                automatic: ({access: panel.accessByRoom})
                extraItems: [{id: "id", title: qsTr("ID column"), shown: panel.idColumnShown}]
                onExtraToggled: function(id) { if (id === "id") panel.idColumnShown = !panel.idColumnShown }
                onLeave: endpointTree.forceActiveFocus()
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.outlineVariant
                Accessible.ignored: true
            }
        }
        TreeView {
            id: endpointTree
            // A zoom changes the row height: the rows already laid out follow it.
            Connections {
                target: Type
                function onRowHeightChanged() { Qt.callLater(function() { if (endpointTree) endpointTree.forceLayout() }) }
            }
            objectName: "endpointTree"
            Accessible.name: qsTr("Device tree")
            // A mouse drag takes a row to the Watchlist, the Plot or the Batch
            // (LP-1g3); the wheel and the scroll bar scroll.
            acceptedButtons: Qt.NoButton
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: treeFilter
            onTopRowChanged: panel.suspendPreviews()
            onBottomRowChanged: panel.suspendPreviews()
            onContentYChanged: contextTimer.restart()
            onExpanded: {
                panel.suspendPreviews()
                guideTimer.restart()
                contextTimer.restart()
                if (!panel.foldBusy && !panel.finding)
                    snapshotTimer.restart()
            }
            onCollapsed: function(row, recursively) {
                panel.suspendPreviews()
                guideTimer.restart()
                contextTimer.restart()
                if (recursively)
                    panel.forgetUnder(row)
                if (!panel.foldBusy && !panel.finding)
                    snapshotTimer.restart()
            }
            onRowsChanged: { guideTimer.restart(); contextTimer.restart() }
            // Current keyboard row is a navigation cursor, not operation
            // selection. Only an explicit click/Enter asks the provider.
            activeFocusOnTab: true
            selectionModel: ItemSelectionModel { model: endpointTree.model }
            // Tab leaves the view and the arrows move within it, as in any
            // grid; TableView itself would step through every cell first (S4-E).
            Keys.onTabPressed: endpointTree.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            Keys.onBacktabPressed: endpointTree.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            Connections {
                target: endpointTree.selectionModel
                function onCurrentChanged() {
                    guideTimer.restart()
                    contextTimer.restart()
                    panel.noteCurrent()
                }
            }
            Keys.onPressed: function(event) {
                if (panel.treeKey(event))
                    event.accepted = true
            }
            // Striped by the rows themselves (family_spec A9): the eye
            // crosses a wide gap from a name to its value.
            alternatingRows: false
            columnWidthProvider: function() { return endpointTree.width }
            rowHeightProvider: function() { return Type.rowHeight }
            onWidthChanged: Qt.callLater(function() { if (endpointTree) endpointTree.forceLayout() })
            // A retired model may have no role data before its reset; the row
            // reads its required roles, never model.display.
            delegate: EndpointTreeRow {
                id: endpointDelegate
                // Dragged: what was picked, each {kind, path} (section 16).
                property var dragged: []
                readonly property var draggedPaths: dragged.map(item => item.path)
                // The keys held at the press: a click picks with them.
                property int pressModifiers: Qt.NoModifier
                picked: panel.isPicked(sourceIndex, panel.pickRevision)
                // Carried by the drag under way (DD-1): its fill lifts in.
                carried: panel.carrying && panel.carriedPaths.indexOf(pathText) >= 0
                reducedMotion: panel.reducedMotion
                Drag.dragType: Drag.Automatic
                Drag.supportedActions: Qt.CopyAction
                Drag.active: endpointDrag.active
                Drag.imageSource: dragBadge.image
                // The badge rides along, so a target in another window can
                // draw its ghost where a refused drop was released.
                Drag.mimeData: ({"application/x-telemetry-paths": JSON.stringify({from: "device", items: endpointDelegate.dragged,
                                                                                   paths: endpointDelegate.draggedPaths,
                                                                                   badge: {url: String(dragBadge.image),
                                                                                           width: dragBadge.width,
                                                                                           height: dragBadge.height}}),
                                "text/plain": endpointDelegate.draggedPaths.join("\n")})
                Drag.onDragFinished: dropAction => panel.dragEnded(endpointDelegate, dropAction)
                DragHandler {
                    id: endpointDrag
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    // Only from a press on the row itself: a window's button over
                    // it keeps its own. Declared before pressPoint, so asked
                    // after it at the press.
                    enabled: pressPoint.active
                    // The lift: the picked rows show they are carried.
                    onActiveChanged: if (active) panel.liftCarried(endpointDelegate.draggedPaths)
                }
                // What is picked is taken at the press, before the drag
                // starts, and its badge made.
                PointHandler {
                    id: pressPoint
                    acceptedButtons: Qt.LeftButton
                    onActiveChanged: {
                        if (!active)
                            return
                        // A press never finds a fill left from a drag before.
                        panel.endCarry()
                        endpointDelegate.pressModifiers = pressPoint.point.modifiers
                        const picked = panel.pickedFor(sourceIndex)
                        endpointDelegate.dragged = picked.map(panel.dropItem).filter(item => item !== null)
                        const first = endpointDelegate.dragged.length > 0 ? endpointDelegate.dragged[0] : null
                        dragBadge.makeCounted(first ? (first.kind === "field" ? endpointDelegate.shownKind
                                                : first.kind === "member" || first.kind === "element" ? endpointDelegate.shownKind
                                                : first.kind) : "",
                                       first ? first.path : "", panel.badgeDetail(sourceIndex, picked),
                                       panel.badgeCounts(sourceIndex, picked))
                    }
                }
                nameColumnWidth: endpointTree.width
                valueColumnWidth: panel.valueColumn
                typeColumnWidth: panel.typeColumn
                accessColumnWidth: panel.accessColumn
                idColumnWidth: panel.idColumn
                columnOrder: panel.groupOrder
                columnId: typeof model.columnId === "string" ? model.columnId : ""
                columnGap: panel.columnGap
                rightClearance: panel.scrollInset
                kind: typeof model.kind === "string" ? model.kind : ""
                category: typeof model.category === "number" ? model.category : 0
                idText: typeof model.idText === "string" ? model.idText : ""
                idWire: typeof model.idWire === "string" ? model.idWire : ""
                idFingerprint: panel.descriptorFingerprint
                countParts: !isEndpoint && !previewChild ? panel.countParts(model) : []
                countFull: !isEndpoint && !previewChild ? panel.countFull(model) : ""
                indentStep: panel.indentStep
                pathText: typeof model.path === "string" && model.path.length > 0 ? model.path
                        : treeFilter.namePath(sourceIndex, "/")
                typeNames: typeof model.typeNames === "string" ? model.typeNames : ""
                matchRun: {
                    void name
                    void depth
                    void endpointTree.rows
                    void panel.findText
                    void panel.kindsShown
                    return panel.finding ? treeFilter.run(endpointTree.index(row, 0)) : ({})
                }
                guideLevel: panel.guideLevel
                guideFrom: panel.guideFrom
                guideTo: panel.guideTo
                watchRefusal: panel.refusalOf(sourceIndex, panel.watchRevision)
                onMeasured: function(value, type) { panel.noteMeasured(value, type) }
                unitSlot: panel.unitSlot
                markSlot: panel.markSlot
                onUnitMeasured: function(width) { panel.noteUnit(width) }
                onBeyondShown: panel.markSeen = true
                typeText: typeof model.typeText === "string" ? model.typeText : ""
                typeSpoken: typeof model.typeSpoken === "string" ? model.typeSpoken : ""
                typeScopesCut: panel.typeScopesCut
                accessText: typeof model.accessText === "string" ? model.accessText : ""
                // Every row of a Field shows its access, its values included
                // (the owner, 20 November 2026).
                accessMark: (isEndpoint || previewChild) && model.category === 1 &&
                    typeof model.readable === "boolean" && typeof model.writable === "boolean"
                    ? (model.readable ? "r" : "-") + (model.writable ? "w" : "-") : ""
                unit: typeof model.unit === "string" ? model.unit : ""
                limitsHint: typeof model.limitsHint === "string" ? model.limitsHint : ""
                rangeBeyond: typeof model.rangeBeyond === "number" ? model.rangeBeyond : 0
                rangeWords: typeof model.rangeWords === "string" ? model.rangeWords : ""
                previewEligible: model.previewEligible === true
                previewAggregate: model.previewAggregate === true
                previewChild: model.previewChild === true
                previewValue: typeof model.previewValue === "string" ? model.previewValue : ""
                previewRounded: typeof model.previewRounded === "string" ? model.previewRounded : ""
                previewState: typeof model.previewState === "string" ? model.previewState : ""
                previewAgeMs: typeof model.previewAgeMs === "number" ? model.previewAgeMs : -1
                previewReason: typeof model.previewReason === "string" ? model.previewReason : ""
                previewsShown: panel.previewsSupported && panel.previewValues
                // Optional for third-party providers. Selection stays owned by the
                // provider, including when it refuses a click while busy.
                highlighted: (isEndpoint && (kept.index !== undefined ? sourceIndex === kept.index
                    : panel.selectedEndpointIndex !== undefined && sourceIndex === panel.selectedEndpointIndex)) || picked
                readonly property int boxState: panel.stateOf(sourceIndex, panel.watchRevision)
                // A struct's, an array's or a group's box counts its values;
                // its tooltip says what a click does before it adds hundreds.
                readonly property var boxTally: boxState >= 0 && (boxState === Qt.PartiallyChecked || model.previewAggregate === true)
                    ? panel.tallyOf(sourceIndex, panel.watchRevision) : null
                watchTally: boxState === Qt.PartiallyChecked ? panel.tallyText(boxTally) : ""
                watchTallyHint: panel.tallyHint(boxTally, boxState)
                // A row the Watchlist cannot hold yet keeps a box, off, with its reason.
                watchable: panel.watchApi ? boxState >= 0 || watchRefusal.length > 0 : panel.canMarkWatch(sourceIndex)
                watchState: panel.watchApi ? Math.max(0, boxState)
                          : panel.isWatchMarked(sourceIndex) ? Qt.Checked : Qt.Unchecked
                watchEnabled: !panel.watchApi || !panel.watchLocked
                watchOffReason: panel.pollingFull
                hint: detail
                watchName: !panel.watchApi ? qsTr("Select %1 for Watchlist").arg(name)
                         : model.previewChild === true ? qsTr("Watch %1").arg(panel.rowPath(sourceIndex))
                         : hasChildren && !isEndpoint ? qsTr("Watch every Field in %1").arg(name)
                         : qsTr("Watch %1").arg(name)
                onWatchToggled: {
                    if (panel.watchApi)
                        panel.toggleWatch(sourceIndex)
                    else
                        panel.toggleWatchMark(sourceIndex)
                }
                onClicked: {
                    // Ctrl and Shift pick rows (16.2); Details still shows
                    // the current one.
                    panel.pickClick(sourceIndex, pressModifiers)
                    if (isEndpoint && (pressModifiers & (Qt.ControlModifier | Qt.ShiftModifier)) === 0)
                        panel.requestSelection(sourceIndex)
                }
                onContextMenuRequested: function(x, y) {
                    panel.openEndpointMenu(sourceIndex, isEndpoint, endpointDelegate, x, y)
                }
            }
            ScrollBar.vertical: ScrollBar { id: endpointScroll }
            // The view lets go of its last rows in one frame and they are
            // deleted after it: hidden with it, they never show under the message.
            Binding {
                target: endpointTree.contentItem
                property: "visible"
                value: endpointTree.rows > 0
            }
            // Not connected, the tree says how it fills, on the view itself.
            Label {
                objectName: "endpointTreeEmpty"
                parent: endpointTree
                anchors.centerIn: parent
                width: parent.width - 2 * Type.padding
                visible: endpointTree.rows === 0 && !!panel.tree && !panel.tree.connected
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textMuted
                text: panel.emptyText
            }
            // The context line, laid over the top row under the header: the
            // folder, then the group's path, each segment a link; a 1 px rule
            // under it. Opaque, so the row under it does not show through.
            Rectangle {
                id: contextLine
                objectName: "endpointTreeContext"
                parent: endpointTree
                z: 2
                visible: panel.contextPath.length > 0
                width: endpointTree.width - panel.scrollInset
                height: Type.rowHeight
                color: Theme.surfaceWindow
                Component.onCompleted: color = Qt.binding(() => panel.palette.base)
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("In group %1").arg(contextLabel.spokenName)
                // A click on the line never reaches the row under it.
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    Accessible.ignored: true
                }
                KindIcon {
                    x: panel.nameXAt(0, 0) - Type.iconSize - Type.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    kind: "group"
                }
                PathLabel {
                    id: contextLabel
                    objectName: "endpointTreeContextPath"
                    x: panel.nameXAt(0, 0)
                    width: Math.max(0, parent.width - x - Type.padding)
                    anchors.verticalCenter: parent.verticalCenter
                    path: panel.contextPath
                    interactive: true
                    tabStop: false
                    leafLink: true
                    font: panel.font
                    leafWeight: Type.headingWeight
                    onSegmentActivated: function(groupPath) { panel.revealGroupPath(groupPath) }
                }
                Rectangle {
                    objectName: "endpointTreeContextRule"
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.outlineVariant
                    Accessible.ignored: true
                }
            }
            Component.onCompleted: afterResetTimer.restart()
        }
        // What the last watch action did, on one line kept at the bottom: always
        // reserved, so nothing moves when it speaks; blank when idle. The whole
        // of a cut line on hover. Undo follows the words it undoes: "Added 4 ·
        // Undo". While the Watchlist polls, why the boxes are off stands in
        // over the last message; that comes back when polling stops.
        // A fixed height: the tree above takes every other pixel.
        Item {
            id: statusRow
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: Math.max(statusMetrics.height + 4, 24)
            Layout.maximumHeight: Layout.preferredHeight
            FontMetrics { id: statusMetrics; font.pointSize: Type.caption }
            UndoNotice {
                id: watchNotice
                objectName: "endpointWatchSelectionStatus"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: treeKeepReads.visible ? treeKeepReads.left : parent.right
                anchors.rightMargin: treeKeepReads.visible ? Type.tight : 0
                // Reserved, blank when idle.
                visible: true
                history: panel.history
                revision: panel.watchApi ? panel.watchRevision : -1
                // The pane's text, bound once the tree is built: read while it is built, a role that
                // ThemedPane (the base type) binds logs a binding loop in Qt 6.12 and the colour is lost.
                Component.onCompleted: color = Qt.binding(() => panel.palette.text)
                standIn: panel.watchApi && panel.watchLocked ? panel.pollingShort : ""
                standInDetail: panel.pollingFull
            }
            // After Ctrl+B added a mixed group to the Batch: one click takes
            // its Commands and Services out again, while its words stand (DD-2).
            LinkButton {
                id: treeKeepReads
                objectName: "treeKeepReads"
                visible: panel.batchCalls.length > 0 && watchNotice.message === panel.batchCallsSaid
                         && watchNotice.standIn.length === 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                font.pointSize: Type.caption
                text: qsTr("Keep only the reads")
                enabled: !!panel.batch && !panel.batch.pending
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Remove this addition's Commands and Services from the Batch. Ctrl+Z puts them back.")
                onClicked: panel.keepOnlyReads()
            }
        }
    }
    // After a reset, on the next turn of the event loop: the open branches
    // kept for this descriptor, else the defaults. A timer of the panel's own
    // dies with it; a callLater closure outlived an unloaded panel and ran in
    // its destroyed context.
    Timer {
        id: afterResetTimer
        interval: 0
        onTriggered: panel.afterReset()
    }
    Connections {
        target: panel.searchSource
        ignoreUnknownSignals: true
        function onModelAboutToBeReset() {
            panel.clearPreviews()
            panel.clearWatchMarks()
            afterResetTimer.stop()
            revealSelection.stop()
            panel.selectionStale = true
        }
        function onModelReset() {
            panel.forgetMeasured()
            panel.findStep = -1
            afterResetTimer.restart()
        }
        function onRowsAboutToBeRemoved() { panel.clearPreviews(); panel.clearWatchMarks() }
        function onRowsAboutToBeInserted() { panel.clearPreviews(); panel.clearWatchMarks(true) }
        function onRowsAboutToBeMoved() { panel.clearPreviews(); panel.clearWatchMarks() }
        function onLayoutAboutToBeChanged() { panel.clearPreviews(); panel.clearWatchMarks() }
        function onDestroyed() { panel.clearPreviews(); panel.clearWatchMarks() }
    }
}
