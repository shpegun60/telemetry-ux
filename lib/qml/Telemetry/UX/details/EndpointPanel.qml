// Field/Command/Service Details (family spec C, Details layout spec, DE-3):
// one stack from the top at natural height - the path with the panel's own
// action, one status line, then each section's table under its own heading row,
// with the endpoint's facts beside it, or above it where they do not fit - in
// one scroll. Every table shows its whole structure, with "–" for values not
// read or called yet. The host owns the provider, buffers and all I/O. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "TreeBranch.js" as TreeBranch
import "TreeKeys.js" as TreeKeys

ThemedPane {
    id: panel
    // No horizontal padding: stripes, hover and selection fills and the
    // header rules span the pane; text stands on L and R (Type.padding).
    padding: 0
    // The top edge's progress line while an action runs. A host that shows
    // its own (the Batch, whose run is one) turns this one off.
    property bool progressShown: true
    // No fading and no flashes: the status line still says what happened.
    property bool reducedMotion: Motion.reduced
    // What Details sends is never undone (UR-1). A host with an UndoRouter
    // gives these words to the area that holds the panel -
    // `UndoScope.refusal: details.undoRefusal` - so Ctrl+Z there outside a
    // field takes back nothing and says why; the Edit menu still names its step.
    readonly property string undoRefusal: commandSelected || serviceSelected
                                          ? qsTr("Undo does not take back what is sent to the device.")
                                          : editing ? qsTr("Nothing is written yet. Cancel puts back the values read.")
                                          : qsTr("Undo does not take back a write. To go back, apply the old value.")
    readonly property bool hasSelection: selection.length > 0
    // Optional: a host hands the facets below one by one, or hands the
    // PanelProvider that has them all (UX-4c). A host's own object with a
    // `details` (and the others) property serves as well.
    property var provider: null
    // The selected endpoint: tables, status line, what it can do (the models'
    // contract is written in EndpointDetails.hpp). Null shows the empty panel.
    property EndpointDetails details: provider && provider.details ? provider.details : null
    // Read, Apply and how a write ended; null: no Read, Cancel or Apply.
    readonly property FieldActions fieldActions: details && details.fieldActions ? details.fieldActions : null
    // Execute, Call and how they ended; null: no Execute and no Call.
    readonly property CallActions calls: details && details.calls ? details.calls : null
    // The device's tree: a breadcrumb's group is revealed in it. Null: only
    // groupRevealRequested is emitted.
    property DeviceTree tree: provider && provider.tree ? provider.tree : null
    // The device's Modbus map: the Modbus line under line 2.
    property ModbusMap modbusMap: provider && provider.modbusMap ? provider.modbusMap : null
    // What the device declares of a value (the row menu's Properties).
    property ValueDeclarations declarations: provider && provider.declarations ? provider.declarations : null
    // What the selection is, null-safe, for the bindings below.
    readonly property string selection: details ? details.selection : ""
    readonly property bool commandSelected: !!details && details.commandSelected
    readonly property bool serviceSelected: !!details && details.serviceSelected
    readonly property bool editing: !!details && details.editing
    readonly property var valuesModel: details ? details.values : null
    readonly property var responsesModel: details ? details.responses : null
    // A property of its own, so a table is handed its model again only when
    // the model is another one (a facet's one change notice moves them all).
    readonly property var definitionsModel: details ? details.definitions : null
    readonly property string writeOutcomeText: fieldActions ? fieldActions.outcomeText : ""
    readonly property string commandOutcomeText: calls ? calls.commandOutcomeText : ""
    readonly property string serviceOutcomeText: calls ? calls.serviceOutcomeText : ""
    property int categoryFilter: 0
    property Component headerComponent: null
    property Component footerComponent: null
    // The header's title: the path. A host that shows something else (the
    // Batch's pane) names it otherwise.
    property string title: selection
    // The widest unit among the values on show (VL-1): every value cell's
    // unit slot is that wide, so the digits stand right on one edge and the
    // units start at one x. Grows while a table shows, back to 0 for another.
    property real widestUnit: 0
    // The widest grid cell of the tables shown (DT-1), so every grid row
    // lays out alike; forgotten with the Field.
    property real widestGridCell: 0
    // The widest grid row index ("[296]"): where every grid row's cells, and
    // an open array's offsets, start.
    property real widestGridIndex: 0
    onTitleChanged: { widestUnit = 0; widestGridCell = 0; widestGridIndex = 0 }
    // A breadcrumb's group was chosen: the Device tree shows it. A provider
    // that can ask its trees (revealGroup) is asked; a host may also listen.
    signal groupRevealRequested(string path)
    function revealGroup(path) {
        groupRevealRequested(path)
        if (tree)
            tree.revealGroup(path)
    }
    // Words before line 2, as the Batch's pane says "Item 3 · "; and the same
    // as the first of the facts beside a table, "3", its lines parted by "\n".
    property string infoPrefix: ""
    property string infoItem: ""
    // Replaces the header's own actions (Read, Cancel, Apply, Execute, Call).
    property Component actionsComponent: null
    // What the panel says with nothing selected, where the title would be.
    property string emptyText: qsTr("Select a Field, Command or Service in the Device tree.")
    readonly property int selectedCategory: commandSelected ? 2 : serviceSelected ? 3 : 1
    readonly property bool selectionMatches: categoryFilter === 0 || (selection.length > 0 && selectedCategory === categoryFilter)
    readonly property bool disconnected: !!details && !details.connected
    // The selection is what was kept when the connection dropped (DE-5): shown
    // as it was last read, with nothing to press that needs a device.
    readonly property bool retained: !!details && details.retained === true
    // The value cell whose editor is open, or was last.
    QtObject {
        id: editor
        property Item cell: null
        property string path: ""
        readonly property bool open: cell !== null && cell.open === true
        // It holds what is no value or is past the device's range: nothing is
        // sent from under it.
        readonly property bool refuses: open && cell.invalid === true
        // The endpoint, or the Batch's item, it was opened on: a list may be on
        // the next one when it closes, and that one is told nothing.
        property string scope: ""
        readonly property bool here: scope === panel.memoryScope
        function note(which, rowPath) {
            cell = which
            path = rowPath
            scope = panel.memoryScope
            if (unsaid.path === rowPath)
                unsaid.words = ""
        }
        // A grid's row grew by a line under its cells: the pane brings that in,
        // at once or when it has grown for it, and lets the row be scrolled away
        // after. Always a turn later and from no handler of a row: scrolling may
        // delete rows, and one deleted while it is told of something ends the
        // program.
        property Item grown: null
        function showLine() {
            const row = grown
            if (!row || row.aside || !row.gridItem || !row.gridItem.editorOpen || row.height > bodyScroll.height) {
                grown = null
                return
            }
            panel.ensureVisible(row.treeView, row.row)
            if (row.treeView.windowTop + row.y + row.height <= bodyScroll.contentY + bodyScroll.height + 0.5)
                grown = null
        }
        // The link ends under it: it closes as a click away closes it.
        function close() {
            if (!open)
                return
            const held = cell.typing === true
            unsaid.take()
            unsaid.path = path
            cell.keep(false, true)
            unsaid.words = here ? cell.refusal : ""
            // Whoever was typing goes on from the same row.
            if (held)
                titleRow.focusFreed(true)
        }
    }
    // While its device is at work the provider takes no value back either. What a
    // cell with a refused text still has to give back is kept here, by the
    // value's path, and given when the work is over: the cell may be scrolled
    // away, folded or deleted by then.
    QtObject {
        id: owed
        property bool standing: false
        property string scope: ""
        property string path: ""
        // The value from before the edit, and the part of the text that the row
        // has until then: one with another value has got that from elsewhere.
        property string before: ""
        property string part: ""
        readonly property bool shut: panel.changesOff || panel.working || panel.disconnected
        onShutChanged: if (!shut) Qt.callLater(owed.settle)
        // A cell's text to its row. Of those not taken now the last one counts,
        // and that is the value from before (ValueCell.check).
        function give(index, rowPath, shown, text, back) {
            const taken = back ? panel.details.takeBackText(index, text) : panel.details.setScalarText(index, text)
            if (!taken && shut && text !== shown) {
                standing = true
                scope = panel.memoryScope
                path = rowPath
                before = text
                part = shown
            } else if (path === rowPath) {
                standing = false
            }
            return taken
        }
        function settle() {
            // An open cell offers its own text again (ValueCell.given).
            if (!standing || shut || (editor.open && editor.here && editor.cell.path === path))
                return
            standing = false
            const values = panel.valuesModel
            if (scope !== panel.memoryScope || !values || typeof values.indexOfPath !== "function")
                return
            const index = values.indexOfPath(path)
            if (index.valid && roleAt(values, index, "editorText") === part)
                standing = !panel.details.takeBackText(index, before)
        }
        // What a row holds, by its role's name, with no delegate made for it.
        function roleAt(values, index, role) {
            const rows = rowsUnder.createObject(panel, { model: values, rootIndex: values.parent(index) })
            const held = index.row < rows.count ? rows.items.get(index.row).model[role] : undefined
            rows.destroy()
            return held
        }
        readonly property Component rowsUnder: DelegateModel { delegate: Item {} }
    }
    // Text that is no value was in no draft, so it is said under its cell until
    // that is opened again or another endpoint is picked.
    QtObject {
        id: unsaid
        // The endpoint, or the Batch's item, that the words are about.
        property string scope: ""
        property string path: ""
        property string words: ""
        // Under the grids of arrays, by the row's path.
        property var ofGrids: ({})
        function wordsFor(rowPath) { return scope === panel.memoryScope && path === rowPath ? words : "" }
        function gridWords(rowPath) { return scope === panel.memoryScope && ofGrids[rowPath] ? ofGrids[rowPath] : "" }
        function noteGrid(rowPath, said) {
            take()
            if (gridWords(rowPath) !== said && (said.length === 0 || editor.here))
                ofGrids = Object.assign({}, ofGrids, { [rowPath]: said })
        }
        function take() {
            if (scope === panel.memoryScope)
                return
            scope = panel.memoryScope
            words = ""
            ofGrids = ({})
        }
        // The values at these paths (null: some) were given another value than
        // the one the words were about: they go.
        function drop(paths) {
            take()
            const taken = rowPath => {
                if (!paths || paths.indexOf(rowPath) >= 0)
                    return true
                // A grid's row, "samples[16…23]", and the elements in it.
                const row = /^(.*)\[(\d+)…(\d+)\]$/.exec(rowPath)
                return !!row && paths.some(path => {
                    const at = /^(.*)\[(\d+)\]$/.exec(path)
                    return !!at && at[1] === row[1] && Number(at[2]) >= Number(row[2]) && Number(at[2]) <= Number(row[3])
                })
            }
            if (words.length > 0 && taken(path))
                words = ""
            const left = {}
            for (const rowPath of Object.keys(ofGrids).filter(rowPath => !taken(rowPath)))
                left[rowPath] = ofGrids[rowPath]
            ofGrids = left
            for (let row = Math.max(0, valueTree.topRow); row <= valueTree.bottomRow; ++row) {
                const item = valueTree.itemAtCell(Qt.point(0, row))
                if (item && item.valueItem && taken(item.rowPath))
                    item.valueItem.refusal = ""
            }
        }
    }
    readonly property var selectionInfo: details && details.selectionInfo ? details.selectionInfo : ({})
    property int valueModelRevision: 0
    property int responseModelRevision: 0
    // Moved one turn after rows come or go; the tables' root indexes follow only the resets.
    property int valueRowsRevision: 0
    property int responseRowsRevision: 0
    // When each table's model was last reset, for the cells that flash once
    // when their value changed (the action's result seen).
    property double valuesResetAt: 0
    property double responsesResetAt: 0
    // Changes are off: what the selection would need them for, in words.
    readonly property bool changesOff: !!details && !details.allowMutations
    property string refusalText: !showSelection || !hasSelection || disconnected || !changesOff ? ""
        : commandSelected ? qsTr("Changes are off. Allow changes to execute this Command.")
        : serviceSelected ? qsTr("Changes are off. Allow changes to call this Service.")
        : selectionInfo.writable === true ? qsTr("Changes are off. Allow changes to edit this Field.") : ""
    // The rows a table shows under its root: a section's under its heading,
    // a Field's from its root row.
    function contentRows(model, withHeading) {
        if (!model || typeof model.rowCount !== "function")
            return 0
        const root = contentRoot(model, withHeading)
        return root && root.valid ? model.rowCount(root) : model.rowCount()
    }
    // A Command or Service that takes nothing: its heading and one quiet
    // line, no table. The request's size says so; a provider without it
    // says so by having no rows.
    readonly property bool noArguments: {
        void valueModelRevision
        void valueRowsRevision
        if (!showSelection || !hasSelection || !(commandSelected || serviceSelected))
            return false
        // Its size is known once its type is (a provider without the
        // schema says neither).
        if (typeof selectionInfo.wireBytes === "number" && typeof selectionInfo.typeText === "string"
            && selectionInfo.typeText.length > 0)
            return selectionInfo.wireBytes === 0
        return !providerBusy && contentRows(valuesModel, true) === 0
    }
    // A Service whose response holds nothing.
    readonly property bool noResponseValues: showResponse && typeof selectionInfo.responseWireBytes === "number"
                                             && typeof selectionInfo.responseTypeText === "string"
                                             && selectionInfo.responseTypeText.length > 0
                                             && selectionInfo.responseWireBytes === 0
    readonly property bool showMetadata: {
        void valueModelRevision
        void valueRowsRevision
        if (!showSelection || disconnected || !hasSelection || selectedCategory !== 1 || editing ||
            !details || !details.definitions)
            return false
        return valuesModel && typeof valuesModel.rowCount === "function" && valuesModel.rowCount() === 0
    }
    // The complete Configurator keeps its empty workspace and host extension
    // slots while offline. Category-only panels show retained outcomes alone.
    readonly property bool showSelection: selectionMatches && (categoryFilter === 0 || !disconnected || retained)
    // A Service's response, below its request: offline too, its values
    // stale or "–" as the provider keeps them.
    readonly property bool showResponse: (categoryFilter === 0 || categoryFilter === 3) && serviceSelected
                                         && showSelection && hasSelection
    // The response the provider holds belongs to the Service on show.
    readonly property bool responseMatches: !details || details.serviceResponseEndpoint.length === 0
                                            || details.serviceResponseEndpoint === selection
    property string contextHelp: serviceSelected
        ? qsTr("Request values start at the device's defaults where it declares them, else at zero. Call sends one request. The response is kept until the next accepted change or session.")
        : commandSelected
        ? qsTr("Arguments start at the device's defaults where it declares them, else at zero. Execute sends the Command once. Accepted does not confirm that the device completed it.")
        : editing
        ? qsTr("You are editing a draft. Apply writes it once, then reads the device again. Floating-point values show the exact encoded value below the input.")
        : qsTr("The type and structure come from the Descriptor. Read reads the Field; expanding its definition does not send requests.")

    // Line 2: the selection in words, "Field · f32 · 4 bytes · read only",
    // and its ID in both forms, for a client written by hand (NT-1).
    readonly property string idWords: typeof selectionInfo.idText === "string" && selectionInfo.idText.length > 0
        ? qsTr("ID %1 (%2)").arg(selectionInfo.idText).arg(selectionInfo.idWire) : ""
    // The descriptor the ID is for (NT-1): an ID changes when the device's
    // model changes, so line 2's tooltip says which model it belongs to.
    readonly property string idNote: idWords.length > 0 && typeof selectionInfo.fingerprint === "string"
        && selectionInfo.fingerprint.length > 0
        ? qsTr("The ID is for descriptor %1; it changes when the device's model changes.").arg(selectionInfo.fingerprint) : ""
    // The type and its members are left out while the table's Type column says
    // them (DE-3).
    readonly property string selectionLine: {
        const brief = selectionInfo.detailBrief
        const detail = typeof brief === "string" && brief.length > 0 && typeShown(columns.tableWidth) ? brief : selectionInfo.detail
        if (typeof detail === "string" && detail.length > 0)
            return infoPrefix + [detail, idWords].filter(part => part.length > 0).join(" · ")
        const parts = [selectedCategory === 2 ? qsTr("Command") : selectedCategory === 3 ? qsTr("Service") : qsTr("Field")]
        if (typeof selectionInfo.typeText === "string" && selectionInfo.typeText.length > 0)
            parts.push(selectionInfo.typeText)
        if (selectedCategory === 1 && typeof selectionInfo.readable === "boolean" && typeof selectionInfo.writable === "boolean")
            parts.push(selectionInfo.readable && selectionInfo.writable ? qsTr("read and write")
                : selectionInfo.readable ? qsTr("read only") : selectionInfo.writable ? qsTr("write only") : qsTr("no access"))
        // The device's range, step and default (VL-1, VL-2) before the size
        // and the ID, so those elide first (VL-3e).
        if (Array.isArray(selectionInfo.limits))
            for (let i = 0; i < selectionInfo.limits.length; ++i)
                parts.push(selectionInfo.limits[i])
        if (typeof selectionInfo.wireBytes === "number" && selectionInfo.wireBytes > 0)
            parts.push(selectionInfo.wireBytes === 1 ? qsTr("1 byte") : qsTr("%L1 bytes").arg(selectionInfo.wireBytes))
        if (idWords.length > 0)
            parts.push(idWords)
        return infoPrefix + parts.join(" · ")
    }
    // The Modbus line under line 2 (MB-1c): where the device serves this Field
    // in the Modbus map it publishes - "Holding 0x3000 · 43001 · FC 03/06/16 ·
    // i16 × 0.1 V · range 0 to 500 V"; a struct by its first and last address.
    // Empty when the device publishes no map, or none for this Field, and on a
    // provider without one (the Batch's item).
    readonly property string modbusLine: {
        const map = modbusMap
        void (map ? map.state : "")
        return selectedCategory >= 1 && hasSelection && map ? map.line(selection) : ""
    }
    QtObject {
        id: facts
        readonly property string modbusHelp: panel.selectedCategory === 1
            ? qsTr("Where a Modbus master reads this Field. Right-click to copy.")
            : qsTr("Where a Modbus master calls it and reads its answer. Right-click to copy.")
        // The same as facts beside the table (DE-3): what the table does not show.
        // A Command's and a Service's type names have no row there, so they stay.
        readonly property var list: {
            if (!columns.beside)
                return []
            const info = panel.selectionInfo
            const out = []
            const add = function(label, text, tip, menu) {
                if (typeof text === "string" && text.length > 0)
                    out.push({ label: label, text: text, tip: tip || "", menu: menu === true })
            }
            const size = function(bytes) {
                return typeof bytes !== "number" ? "" : bytes === 1 ? qsTr("1 byte") : qsTr("%L1 bytes").arg(bytes)
            }
            const typed = function(type, bytes) {
                return [type, size(bytes)].filter(part => typeof part === "string" && part.length > 0).join("\n")
            }
            add(qsTr("Item"), panel.infoItem)
            add(qsTr("Kind"), typeof info.kindText === "string" ? info.kindText
                : panel.commandSelected ? qsTr("Command") : panel.serviceSelected ? qsTr("Service") : qsTr("Field"))
            if (panel.selectedCategory === 1) {
                if (!panel.typeShown(columns.tableWidth))
                    add(qsTr("Type"), info.typeText)
                add(qsTr("Size"), size(info.wireBytes))
            } else {
                // One that takes or gives nothing says so in its table.
                if (info.wireBytes !== 0)
                    add(qsTr("Request"), typed(info.typeText, info.wireBytes))
                if (panel.serviceSelected && info.responseWireBytes !== 0)
                    add(qsTr("Response"), typed(info.responseTypeText, info.responseWireBytes))
            }
            if (panel.idWords.length > 0)
                add(qsTr("ID"), qsTr("%1 (%2)").arg(info.idText).arg(info.idWire), panel.idNote)
            const map = panel.modbusMap
            const parts = panel.modbusLine.length > 0 && map && typeof map.facts === "function" ? map.facts(panel.selection) : []
            add(qsTr("Modbus"), parts.length > 0 ? parts.join("\n") : panel.modbusLine, modbusHelp, true)
            return out
        }
    }
    // The status line: {text, failed, tip}, the state said once. A provider
    // that says it (detailsStatus) is taken at its word; otherwise it is made
    // here.
    readonly property var statusInfo: {
        void valueModelRevision
        void valueRowsRevision
        const said = details && details.status && typeof details.status.text === "string" ? details.status : null
        // What stands there to be answered is not put aside.
        if (sendAgainDialog.notRun.length > 0 && hasSelection)
            return said && (said.typedBefore || said.typedWaits) ? Object.assign({}, said, { text: sendAgainDialog.notRun + " " + said.text, warning: true })
                                                                 : ({ text: sendAgainDialog.notRun, failed: false, warning: true, tip: "" })
        if (said)
            return said
        if (!hasSelection)
            return ({ text: "", failed: false, tip: "" })
        if (providerBusy)
            return ({ text: commandSelected ? qsTr("Executing…") : serviceSelected ? qsTr("Calling…")
                            : editing ? qsTr("Writing…") : qsTr("Reading…"), failed: false, tip: "" })
        if (selectedCategory === 1 && editing)
            return ({ text: qsTr("Edited, not applied"), failed: false, tip: "" })
        const outcome = selectedCategory === 2 ? commandOutcomeText : selectedCategory === 3 ? serviceOutcomeText
            : writeOutcomeText
        const attention = selectedCategory === 2 ? !!calls && calls.commandOutcomeNeedsAttention
            : selectedCategory === 3 ? !!calls && calls.serviceOutcomeNeedsAttention
            : !!fieldActions && fieldActions.outcomeNeedsAttention
        if (outcome.length > 0)
            return ({ text: outcome, failed: attention, tip: "" })
        const read = !!valuesModel && typeof valuesModel.rowCount === "function" && valuesModel.rowCount() > 0
            && valuesModel.shape !== true
        return ({ text: selectedCategory === 2 ? qsTr("Not executed yet") : selectedCategory === 3 ? qsTr("Not called yet")
                        : read ? qsTr("Read") : qsTr("Not read yet"), failed: false, tip: "" })
    }
    // What a category panel keeps from before the connection dropped. A kept
    // selection has its own status line.
    readonly property string retainedText: {
        if (!disconnected || (retained && showSelection && hasSelection))
            return ""
        const parts = []
        // A category panel keeps its kind's; the whole panel the selection's,
        // or every kind's with nothing selected.
        const kind = categoryFilter !== 0 ? categoryFilter : hasSelection ? selectedCategory : 0
        const add = function(category, text) {
            if ((kind === 0 || kind === category) && typeof text === "string" && text.length > 0)
                parts.push(text)
        }
        add(1, writeOutcomeText)
        add(2, commandOutcomeText)
        add(3, serviceOutcomeText)
        return parts.length > 0 ? qsTr("Before the connection dropped: %1").arg(parts.join(" · ")) : ""
    }
    background: Rectangle { color: Theme.surfaceWindow }

    // Columns (family spec A3): Name fills; Value is as wide as the widest
    // value shown, growing only; Type as wide as the widest type, 40 to 128 px;
    // Type hides before Name gets narrower than 96 px. Nothing scrolls sideways.
    // The widths are the panel's, so every table's Value and Type stand at
    // one x.
    property real valueSeen: 0
    property real numberSeen: 0
    property real typeSeen: 0
    function noteValue(width, numeric) {
        if (width > valueSeen) valueSeen = width
        if (numeric && width > numberSeen) numberSeen = width
    }
    function noteType(width) { if (width > typeSeen) typeSeen = width }
    // The widest type with its scopes cut to "…::" (the review's 14.2).
    property real typeShortSeen: 0
    function noteShortType(width) { if (width > typeShortSeen) typeShortSeen = width }
    function resetColumns() { valueSeen = 0; numberSeen = 0; typeSeen = 0; typeShortSeen = 0; form.names = 0; ++columnEpoch }
    Connections { target: Type; function onBodyChanged() { panel.resetColumns() } }
    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    // One arrangement for every section of the panel: Details' by default,
    // the Batch pane's item by its own key.
    property string columnsKey: "details"
    ColumnArrangement {
        id: columnLayout
        objectName: "detailColumnLayout"
        key: panel.columnsKey
        columns: [
            {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
            {id: "value", title: qsTr("Value"), kind: "number"},
            {id: "range", title: qsTr("Range"), kind: "text", optional: true},
            {id: "type", title: qsTr("Type"), kind: "text", optional: true}
        ]
    }
    readonly property var userEms: {
        void columnLayout.revision
        return {name: columnLayout.widthEms("name"), value: columnLayout.widthEms("value"), range: columnLayout.widthEms("range"),
                type: columnLayout.widthEms("type")}
    }
    // A width the user gave, in pixels at this zoom; never past 60 % of the table.
    function userWidth(id, width) {
        const ems = userEms[id]
        return ems > 0 ? Math.min(ems * Type.bodyPixels, width * 0.6) : 0
    }
    readonly property string typeVisibility: { void columnLayout.revision; return columnLayout.visibility("type") }
    // Type before Value, as the user may put it.
    readonly property bool typeFirst: { void columnLayout.revision; return columnLayout.indexOf("type") < columnLayout.indexOf("value") }
    // The tables of an endpoint without arrays are laid out from the left, with
    // its facts beside them where they fit (DE-3); one with an array hangs its
    // columns from the right edge, as the functions below say.
    FormColumns {
        id: columns
        active: form.compact
        texts: form.texts
        nameFont: panel.font
        order: { void columnLayout.revision; return ["value", "range", "type"].sort((a, b) => columnLayout.indexOf(a) - columnLayout.indexOf(b)) }
        stored: panel.userEms
        typeVisibility: panel.typeVisibility
        rangeVisibility: ranges.visibility
        typeHeld: dragged.typeHeld
        rangeHeld: dragged.rangeHeld
        rangeDeclared: ranges.declared
        rangeNeed: ranges.natural
        valueSeen: panel.valueSeen
        numberSeen: panel.numberSeen
        typeSeen: panel.typeSeen
        typeShortSeen: panel.typeShortSeen
        namesSeen: form.names
        unitSeen: panel.widestUnit
        paneWidth: panel.width
        bodyWidth: bodyColumn.width
        barWidth: bodyBar.implicitWidth
    }
    function valueWidth(width) {
        if (form.compact)
            return columns.at(width).cells.value.width
        const user = userWidth("value", width)
        return user > 0 ? Math.max(Type.bodyPixels * 4.2, numberSeen, user) : form.valueWidth(width)
    }
    function typeWideWidth() { return Math.min(Type.bodyPixels * 9.6, Math.max(Type.bodyPixels * 3, typeSeen)) }
    function typeNarrowWidth() {
        return typeShortSeen > 0 ? Math.min(typeWideWidth(), Math.max(Type.bodyPixels * 3, typeShortSeen)) : typeWideWidth()
    }
    // What Name keeps beside a type column this wide: past the chevron and
    // the kind's glyph.
    function nameRoom(width, type) {
        return width - Type.padding * 2 - valueWidth(width) - type - Type.columnGap * 2 - Type.indent
             - Type.iconSize - Type.spacing
    }
    // The type scopes give way before Type hides (the review's 14.2): the
    // whole column reads "…::Config" while the full names would leave Name
    // less than 7.2 body heights.
    function typeScopesCut(width) {
        if (form.compact)
            return columns.at(width).scopesCut
        return userWidth("type", width) <= 0 && typeNarrowWidth() < typeWideWidth()
            && ranges.roomBeside(width, typeWideWidth()) < 0
    }
    function typeWidth(width) {
        if (form.compact) {
            const type = columns.at(width).cells.type
            return type ? type.width : 0
        }
        const user = userWidth("type", width)
        return user > 0 ? Math.max(Type.bodyPixels * 1.5, user) : typeScopesCut(width) ? typeNarrowWidth() : typeWideWidth()
    }
    // Type shows while Name keeps 7.2 body heights, 7.5 beside a Range column,
    // and never where Range itself had to give way (DE-2) - or always, or
    // never, as the user chose in the header's menu.
    function typeByRoom(width) {
        return form.compact ? columns.at(width).typeByRoom
                            : ranges.typeFits(width) && ranges.roomBeside(width, typeWidth(width)) >= 0
    }
    // Held while a line is dragged: a column that came or went by room would
    // take the line from under the pointer.
    QtObject { id: dragged; property var typeHeld: null; property var rangeHeld: null }
    // The Range column (DE-2): the declared range right after the value, for an
    // endpoint any value of which declares one. It is never cut: where its
    // longest text does not leave Name 7.2 body heights, the column is not
    // there and the row's tooltip says the range.
    TextMetrics { id: rangeWidestText; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: ranges.widest }
    TextMetrics { id: rangeHeadingText; font.pointSize: Type.caption; text: qsTr("Range") }
    QtObject {
        id: ranges
        // The endpoint's longest range text, from its types (selectionInfo).
        property string widest: ""
        readonly property bool declared: widest.length > 0
        readonly property string visibility: { void columnLayout.revision; return columnLayout.visibility("range") }
        readonly property real natural: declared
            ? Math.ceil(Math.max(rangeWidestText.advanceWidth, rangeHeadingText.advanceWidth)) + 1 : 0
        function width(table) {
            const cell = form.compact ? columns.at(table).cells.range : undefined
            return cell ? cell.width : Math.max(natural, panel.userWidth("range", table))
        }
        function byRoom(table) {
            return form.compact ? columns.at(table).rangeByRoom
                                : declared && panel.nameRoom(table, width(table)) >= Type.bodyPixels * 7.2
        }
        function shown(table) {
            if (form.compact)
                return columns.at(table).cells.range !== undefined
            return !declared || visibility === "hidden" ? false : visibility === "shown" ? true
                 : dragged.rangeHeld !== null ? dragged.rangeHeld === true : byRoom(table)
        }
        function typeFits(table) { return !declared || visibility === "hidden" || shown(table) }
        // What Name has to spare beside Value and a Type this wide.
        function roomBeside(table, typeWidth) {
            return shown(table)
                ? panel.nameRoom(table, typeWidth) - width(table) - Type.columnGap - Type.bodyPixels * 7.5
                : panel.nameRoom(table, typeWidth) - Type.bodyPixels * 7.2
        }
        // The columns right of Name that show, in the user's order.
        function order(table) {
            if (form.compact)
                return columns.at(table).order
            void columnLayout.revision
            const list = ["value"]
            if (shown(table))
                list.push("range")
            if (panel.typeShown(table))
                list.push("type")
            return list.sort(function(a, b) { return columnLayout.indexOf(a) - columnLayout.indexOf(b) })
        }
        function widthOf(id, table) {
            return id === "value" ? panel.valueWidth(table) : id === "range" ? width(table) : panel.typeWidth(table)
        }
        // They hang from the right edge.
        function x(id, table) {
            if (form.compact) {
                const cell = columns.at(table).cells[id]
                return cell ? cell.x : table - Type.padding
            }
            const list = order(table)
            let right = table - Type.padding
            for (let at = list.length - 1; at >= 0; --at) {
                const left = right - widthOf(list[at], table)
                if (list[at] === id)
                    return left
                right = left - Type.columnGap
            }
            return right - widthOf(id, table)
        }
        // Where an array's grid lines end: the Range column's room is theirs
        // while it stands right of Value, so it costs no cells.
        function gridEnd(table) {
            const list = order(table)
            const after = list[list.indexOf("value") + 1] === "range" ? Type.columnGap + width(table) : 0
            return x("value", table) + panel.valueWidth(table) + after
        }
    }
    function typeShown(width) {
        if (form.compact)
            return columns.at(width).cells.type !== undefined
        return typeVisibility === "shown" ? true : typeVisibility === "hidden" ? false
             : dragged.typeHeld !== null ? dragged.typeHeld === true : typeByRoom(width)
    }
    // Value, Range and Type hang from the right edge in the user's order.
    function typeX(width) { return ranges.x("type", width) }
    function valueX(width) { return ranges.x("value", width) }
    // Where the first column starts, whichever it is; Name ends a gap before it.
    function firstX(width) { return ranges.x(ranges.order(width)[0], width) }
    function nameEnd(width) { return firstX(width) - Type.columnGap }
    // The header's columns of a table this wide, left to right.
    function columnCells(width) {
        if (form.compact)
            return columns.headerCells(width, {name: qsTr("Name"), value: qsTr("Value"), range: qsTr("Range"), type: qsTr("Type")})
        const order = ranges.order(width)
        // Name keeps the room that lets the last automatic column show by itself.
        const room = typeShown(width) && typeVisibility === "auto" ? ranges.roomBeside(width, typeWidth(width))
                   : ranges.shown(width) && ranges.visibility === "auto"
                     ? nameRoom(width, ranges.width(width)) - Type.bodyPixels * 7.2 : -1
        const nameWidth = Math.max(0, nameEnd(width) - Type.padding)
        const name = {id: "name", x: Type.padding, width: nameWidth, title: qsTr("Name"), movable: false, resizable: false,
                      flex: true, min: room >= 0 ? Math.max(Type.nameFloor, nameWidth - room) : Type.nameFloor}
        const cells = {
            value: {id: "value", title: qsTr("Value"), min: Math.max(Type.bodyPixels * 4.2, numberSeen)},
            range: {id: "range", title: qsTr("Range"), min: ranges.natural},
            type: {id: "type", title: qsTr("Type"), min: Type.bodyPixels * 1.5}
        }
        return [name].concat(order.map(function(id) {
            return Object.assign(cells[id], {x: ranges.x(id, width), width: ranges.widthOf(id, width), movable: true,
                                             resizable: true, max: width * 0.6})
        }))
    }

    // The room a value of a type may need, in characters: a value not read
    // yet takes it, so the Value column and a grid's lines are the same
    // before the read and after it.
    QtObject {
        id: typeRoom
        readonly property var numbers: ({bool: 5, u8: 3, i8: 4, u16: 5, i16: 6, u32: 10, i32: 11,
                                         u64: 20, i64: 20, f32: 14, f64: 20})
        // A number's or a bool's longest; an enum's longest name of the
        // choices given; 0 where the type does not say.
        function chars(typeText, choices) {
            const known = numbers[typeText]
            if (known !== undefined)
                return known
            let most = 0
            for (let i = 0; choices !== undefined && i < choices.length; ++i)
                most = Math.max(most, String(choices[i].label).replace(/ \(-?\d+\)$/, "").length)
            return most
        }
    }
    // A footnote under its table: one caption line at the rows' names,
    // elided, the whole of it in the tooltip.
    component Footnote: Label {
        id: note
        Layout.fillWidth: true
        Layout.topMargin: Type.tight
        Layout.leftMargin: Type.padding + Type.indent
        Layout.rightMargin: Type.padding
        textFormat: Text.PlainText
        elide: Text.ElideRight
        maximumLineCount: 1
        font.pointSize: Type.caption
        color: Theme.textMuted
        Accessible.name: text
        HoverHandler { id: noteHover }
        PlainToolTip { delay: 700; visible: noteHover.hovered && note.truncated; text: note.text }
    }
    // A section with no values: one quiet line where its first row would be.
    component QuietLine: Label {
        Layout.fillWidth: true
        Layout.preferredHeight: Type.rowHeight
        Layout.leftMargin: Type.padding + Type.indent
        Layout.rightMargin: Type.padding
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pointSize: Type.caption
        color: Theme.textMuted
    }

    // Execute and Call, by the button or by the keys: what the device wants a person asked about,
    // and what may have run on it already, its answer lost with the connection, is asked about first.
    QtObject {
        id: sending
        function press() {
            const asked = panel.calls.question()
            sendAgainDialog.notRun = ""
            if (!asked || (!asked.title && !asked.text && !asked.reason))
                send()
            else
                sendAgainDialog.ask(asked, panel.serviceSelected ? qsTr("Call it again?") : qsTr("Execute it again?"))
        }
        function send() {
            if (panel.commandSelected)
                panel.calls.executeCommand()
            else if (panel.serviceSelected)
                panel.calls.callService()
        }
    }
    SendAgainDialog {
        id: sendAgainDialog
        objectName: "detailsRepeatDialog"
        wordsName: "detailsRepeatWords"
        of: panel.calls
        which: panel.selection
        now: () => panel.calls.question()
        able: () => panel.commandSelected ? panel.calls.canExecute : panel.serviceSelected && panel.calls.canCallService
        onRun: sending.send()
    }
    // Why it was not run stands until there is something newer: another endpoint, or how one of them ended.
    onSelectionChanged: if (selection.length > 0 && selection !== sendAgainDialog.asked) sendAgainDialog.notRun = ""
    onCommandOutcomeTextChanged: sendAgainDialog.notRun = ""
    onServiceOutcomeTextChanged: sendAgainDialog.notRun = ""

    // Ctrl+Enter: Apply a draft, Execute a Command, Call a Service.
    function primaryAction() {
        if (!showSelection || !hasSelection || actionsComponent !== null || editor.refuses)
            return false
        if (commandSelected)
            return calls && calls.canExecute ? (sending.press(), true) : false
        if (serviceSelected)
            return calls && calls.canCallService ? (sending.press(), true) : false
        return editing && fieldActions && fieldActions.canApply ? (fieldActions.apply(), true) : false
    }
    Keys.onPressed: function(event) {
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier))
            event.accepted = panel.primaryAction()
    }
    // The pane's one scroll moves just enough to show a table's row whole:
    // the tables take their whole height and never scroll themselves.
    function ensureVisible(view, row) {
        if (!view || row < 0 || row >= view.rows)
            return
        // A row outside the table's window has no delegate: its place is
        // estimated from the rows' even height.
        const item = view.itemAtCell(Qt.point(0, row))
        const rowY = item ? item.y : row * (view.rows > 0 ? view.contentHeight / view.rows : Type.rowHeight)
        const top = view.windowTop + rowY
        // A row made current stands above the line that waits at the lower edge.
        const bottom = top + (item ? item.height : Type.rowHeight)
                     + (view === valueTree && defaultsBar.offered && defaultsBar.mayWait ? defaultsBar.height : 0)
        if (top < bodyScroll.contentY)
            bodyScroll.contentY = Math.max(0, top)
        else if (bottom > bodyScroll.contentY + bodyScroll.height)
            bodyScroll.contentY = Math.min(Math.max(0, bodyScroll.contentHeight - bodyScroll.height),
                                           bottom - bodyScroll.height)
        view.forceLayout()
    }
    // The cell after or before row that takes text, opened; false at the end, and
    // while none does: looking for one would scroll the whole table past, from a
    // handler of a row that is deleted on the way, and that ends the program.
    function openNext(view, row, forward) {
        const none = changesOff || working
        for (let r = row + (forward ? 1 : -1); !none && r >= 0 && r < view.rows; r += forward ? 1 : -1) {
            ensureVisible(view, r)
            const item = view.itemAtCell(Qt.point(0, r))
            // A grid row opens at its first cell going on, its last going back.
            if (item && item.isGrid === true) {
                const cell = forward ? 0 : item.gridCount - 1
                if (item.beginCell(cell)) {
                    setCurrentRow(view, r)
                    view.gridColumn = cell
                    return true
                }
                continue
            }
            if (item && item.valueItem && item.valueItem.canOpen) {
                // F2 after this is for the value edited last.
                setCurrentRow(view, r)
                return item.valueItem.begin()
            }
        }
        view.forceActiveFocus()
        return false
    }
    // F2 or Enter opens the current row's cell.
    function openCurrent(view, event) {
        const editKey = event.key === Qt.Key_F2 || ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
            && !(event.modifiers & Qt.ControlModifier))
        if (!editKey || view.currentRow < 0)
            return
        const item = view.itemAtCell(Qt.point(0, view.currentRow))
        if (item && item.isGrid === true) {
            event.accepted = item.beginCell(Math.min(view.gridColumn, item.gridCount - 1))
            return
        }
        if (item && item.valueItem && item.valueItem.canOpen)
            event.accepted = item.valueItem.begin()
    }
    // A Field picked is read once by itself, with changes off too, since a read
    // changes nothing: one read per selection, none for a Field already read and
    // none while another request is pending and none over a draft. Anything the
    // provider starts before the turn ends (a Read pressed, a host's own
    // request) takes its place.
    readonly property string selectedPath: hasSelection ? selection : ""
    // The definition table is made again for every selection. A filter change
    // under a table that has rows open leaves the TreeView's flattened rows
    // behind (the members listed twice, or the rows of the Field before); a
    // table made after the change starts from the model as it is.
    property bool metadataFresh: true
    Timer { id: metadataRebuild; interval: 0; onTriggered: panel.metadataFresh = true }
    property bool readArmed: false
    onSelectedPathChanged: {
        metadataFresh = false
        metadataRebuild.restart()
        // Another endpoint: this panel's own folds are forgotten.
        if (foldMemory === null)
            ownMemory.clear()
        resetColumns()
        rootFetch.restart()
        readArmed = selectedPath.length > 0
        readTimer.restart()
        bodyScroll.contentY = 0
        if (!editor.open)
            editor.path = ""
    }
    readonly property bool providerBusy: !!details && details.busy
    // ... and not only because it reads the Field again under an open cell: the cells
    // take text all the same then, and nothing here says that it works. May still change.
    readonly property bool working: providerBusy && details.rereads !== true
    // An action ran and ended: the status line's time flashes once, so a
    // Read at the same values is visibly new. A failure does not flash: its
    // glyph and words say it.
    property bool wasBusy: false
    property int statusFlashes: 0
    readonly property bool statusFlashing: statusRow.flashing
    function flashStatus() {
        if (reducedMotion || statusInfo.failed === true || !statusRow.canFlash)
            return
        ++statusFlashes
        statusRow.flash()
    }
    onWorkingChanged: {
        if (working) {
            readArmed = false
            wasBusy = true
            statusSettled.stop()
        } else if (wasBusy) {
            wasBusy = false
            statusSettled.restart()
        }
    }
    // The flash reads the status line as the finished action left it: the
    // provider's one change notice moves busy and the line together, and the
    // line's binding may not have caught up when busy is told first (it did
    // only because a reset of the values made it read again; a Read of the
    // same Field now keeps its rows).
    Timer { id: statusSettled; interval: 0; onTriggered: panel.flashStatus() }
    Timer { id: readTimer; interval: 0; onTriggered: panel.readSelection() }
    function readSelection() {
        if (!readArmed)
            return
        readArmed = false
        if (!showSelection || !hasSelection || selectedCategory !== 1 || disconnected
            || !details || selectionInfo.readable === false
            || providerBusy || editing || !fieldActions || !fieldActions.canRefresh)
            return
        // A structure-only table (shape) is not read yet.
        const values = valuesModel
        if (values && typeof values.rowCount === "function" && values.rowCount() > 0 && values.shape !== true)
            return
        fieldActions.refresh()
    }
    // One root per table: a section heading (Arguments, Request, Response) or
    // the Field's own root row, never both. Under a heading the table shows the
    // struct's members; a Field keeps its root row (spec A).
    readonly property bool headed: {
        // The model says what it holds at the moment it is reset; the
        // provider's selection flags may follow a moment later.
        void valueModelRevision
        const values = valuesModel
        return values && typeof values.sectioned === "function" ? values.sectioned()
            : commandSelected || serviceSelected
    }
    function contentRoot(model, withHeading) {
        if (!model || typeof model.index !== "function")
            return undefined
        if (withHeading === false)
            return model.index(-1, -1)
        return typeof model.contentRoot === "function" ? model.contentRoot() : model.index(-1, -1)
    }
    function viewCaughtUp(view) {
        if (view.section === "value" || view.section === "request" ? view.headed !== panel.headed : false)
            return false
        const wanted = contentRoot(view.model, view.headed)
        return !wanted || !wanted.valid ? !view.rootIndex.valid
               : view.rootIndex.valid && view.rootIndex.row === wanted.row && view.rootIndex.model === wanted.model
    }
    function fetchRoot(model, withHeading) {
        const root = contentRoot(model, withHeading)
        if (root && root.valid && model.canFetchMore(root)) {
            model.fetchMore(root)
        }
    }
    // The tables are set to their defaults and what the user had opened when
    // the model, the selection or the panel itself arrives.
    onValuesModelChanged: rootFetch.restart()
    Component.onCompleted: { form.decide(); rootFetch.restart() }
    Timer {
        id: rootFetch
        interval: 0
        onTriggered: panel.settleTables()
    }
    // The root's rows fetched and the folds restored. A model reset asks for
    // it on the next turn (its rows cannot be fetched while it resets); the
    // end of a read does it at once, before a frame can draw the new root
    // alone (DT-3: the first Read of a struct Field showed "Config" closed
    // for a frame, in about one run of five).
    function settleTables() {
        rootFetch.stop()
        // Rows fetched under a root the table has not taken yet would be
        // shown twice once it does.
        if (typeof valueTree === "undefined" || !valueTree || panel.viewCaughtUp(valueTree))
            panel.fetchRoot(panel.valuesModel, panel.headed)
        if (typeof responseTree === "undefined" || !responseTree || panel.viewCaughtUp(responseTree))
            panel.fetchRoot(panel.responsesModel, true)
        if (typeof valueTree !== "undefined" && valueTree && !panel.showMetadata)
            panel.restoreFolds(valueTree)
        if (typeof responseTree !== "undefined" && responseTree && responseSection.hasRows)
            panel.restoreFolds(responseTree)
    }

    // A section's heading row is its table's header: the section's name in
    // the Name column's place on L, "Value" over the values and "Type", and
    // the rule under the row. A Field's table has no section name: its
    // column reads "Name". A section with no values shows its name alone.
    component TableHeading: Item {
        id: heading
        required property var view
        property string title: ""
        property bool bare: false
        implicitHeight: Type.rowHeight
        z: 1 // the resize guide lies over the rows
        readonly property real tableWidth: view ? view.width : width
        Accessible.role: title.length > 0 ? Accessible.Heading : Accessible.ColumnHeader
        Accessible.name: title.length > 0 ? title : qsTr("Name, Value, Type")
        Label {
            objectName: "tableHeadingName"
            // A Field's "Name" over its root row's name, past the glyph's slot.
            x: heading.title.length > 0 ? Type.padding : Type.padding + Type.indent + Type.iconSize + Type.spacing
            width: Math.max(0, (heading.bare ? heading.width - Type.padding : panel.nameEnd(heading.tableWidth)) - x)
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            elide: Text.ElideRight
            text: heading.title.length > 0 ? heading.title : qsTr("Name")
            color: heading.title.length > 0 ? Theme.textPrimary : Theme.textSecondary
            font.pointSize: Type.caption
            font.weight: heading.title.length > 0 ? Type.headingWeight : Type.bodyWeight
            Accessible.ignored: true
        }
        Label {
            objectName: "tableHeadingValue"
            visible: !heading.bare
            x: panel.valueX(heading.tableWidth)
            width: panel.valueWidth(heading.tableWidth)
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Value"); color: Theme.textSecondary; font.pointSize: Type.caption
            horizontalAlignment: Text.AlignRight
            Accessible.ignored: true
        }
        Label {
            objectName: "tableHeadingRange"
            x: ranges.x("range", heading.tableWidth)
            width: ranges.width(heading.tableWidth)
            visible: !heading.bare && ranges.shown(heading.tableWidth)
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Range"); color: Theme.textSecondary; font.pointSize: Type.caption
            Accessible.ignored: true
        }
        Label {
            objectName: "tableHeadingType"
            x: panel.typeX(heading.tableWidth)
            width: panel.typeWidth(heading.tableWidth)
            visible: !heading.bare && panel.typeShown(heading.tableWidth)
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Type"); color: Theme.textSecondary; font.pointSize: Type.caption
            Accessible.ignored: true
        }
        Rectangle {
            objectName: "tableHeadingRule"
            visible: !heading.bare
            anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.outlineVariant
        }
        // CO-1: drag a gap to size Value or Type, a title to swap them,
        // right-click to hide Type or put the columns back; one Tab stop.
        ColumnHeader {
            objectName: "detailColumnHeader"
            visible: !heading.bare
            anchors.fill: parent
            layout: columnLayout
            cells: panel.columnCells(heading.tableWidth)
            gap: Type.columnGap
            guideHeight: heading.view ? heading.view.height : 0
            fromRight: !form.compact
            spare: form.compact ? columns.at(heading.tableWidth).spare : 0
            automatic: ({range: ranges.byRoom(heading.tableWidth), type: panel.typeByRoom(heading.tableWidth)})
            onResizingChanged: {
                const range = resizing >= 0 ? ranges.shown(heading.tableWidth) : null
                dragged.typeHeld = resizing >= 0 ? panel.typeShown(heading.tableWidth) : null
                dragged.rangeHeld = range
            }
            onLeave: if (heading.view) heading.view.forceActiveFocus()
        }
    }
    // ---- Fold memory (spec F): what the user opened, by path ----
    // A host's own (the Batch's, scoped by item) or this panel's, scoped by
    // the selected endpoint and forgotten when another is selected.
    property var foldMemory: null
    property string foldScope: ""
    readonly property var memory: foldMemory !== null ? foldMemory : ownMemory
    readonly property string memoryScope: foldScope.length > 0 ? foldScope : "endpoint:" + selection
    FoldMemory { id: ownMemory }
    // The root row of a Field's table opens by default; one constant.
    readonly property bool rootOpenByDefault: true
    // Bumped when the columns are measured again (zoom, another selection).
    property int columnEpoch: 0

    // How the endpoint's tables are laid out. The provider says it from the
    // type; an endpoint keeps its answer while the device is away and the
    // provider has nothing to say.
    QtObject {
        id: form
        property string scope: ""
        // No array in it: the columns stand from the left (FormColumns).
        property bool compact: false
        // What the provider says of its widest texts.
        property var texts: ({})
        // The right end of the longest name, by its row's place in the tree.
        property real names: 0
        // Value's own width beside an array, before the user sizes it.
        function valueWidth(table) {
            const most = Math.max(Math.min(Type.bodyPixels * 16.5, table * 0.4), panel.numberSeen)
            return Math.min(Math.max(Type.bodyPixels * 4.2, panel.valueSeen), most)
        }
        function decide() {
            const said = typeof panel.selectionInfo.compactForm === "boolean"
            if (!said && scope === panel.memoryScope)
                return
            const range = panel.selectionInfo.widestRange
            scope = panel.memoryScope
            texts = said ? panel.selectionInfo : ({})
            compact = said && panel.selectionInfo.compactForm
            ranges.widest = typeof range === "string" ? range : ""
        }
    }
    onSelectionInfoChanged: form.decide()
    onMemoryScopeChanged: {
        form.decide()
        // Nothing is selected for a moment while a link comes or goes.
        if (selection.length > 0)
            unsaid.take()
    }

    // The tail of a path, after its last "/" or "." a backslash does not
    // escape: "device/Config" -> "Config", "device/Config.Gain" -> "Gain",
    // "power\.meter/Voltage" -> "Voltage"; a name's own escapes dropped.
    function lastSegment(path, fallback) {
        let cut = -1
        for (let i = 0; i < path.length; ++i) {
            if (path[i] === "\\") { ++i; continue }
            if (path[i] === "/" || path[i] === ".")
                cut = i
        }
        const tail = (cut >= 0 ? path.substring(cut + 1) : path).replace(/\\(.)/g, "$1")
        return tail.length > 0 ? tail : fallback
    }
    function setCurrentRow(view, row) {
        if (row < 0 || row >= view.rows)
            return
        view.selectionModel.setCurrentIndex(view.index(row, 0), ItemSelectionModel.ClearAndSelect)
        if (!view.noteBusy)
            ensureVisible(view, row)
    }
    function rowHasChildren(view, row) {
        const model = view.model
        if (!model)
            return false
        const index = view.index(row, 0)
        // A grid row's elements are its cells (DT-1): it never opens.
        return model.hasChildren(index) && !(typeof model.isGrid === "function" && model.isGrid(index))
    }
    function pathOfRow(view, row) {
        const model = view.model
        return model && typeof model.pathOf === "function" ? model.pathOf(view.index(row, 0)) : ""
    }
    function isRangePath(path) { return path.indexOf("…") >= 0 }
    // The branch's own parent row: the nearest row above at a shallower depth.
    function parentRow(view, row) {
        const depth = view.depth(row)
        for (let r = row - 1; r >= 0; --r)
            if (view.depth(r) < depth)
                return r
        return -1
    }
    // Opens everything under a row that is loaded or cheap to load: never the
    // elements of a range, never more than 2,000 rows (spec E).
    function expandUnder(view, row) {
        if (row < 0 || row >= view.rows)
            return
        const model = view.model
        const base = view.depth(row)
        view.expand(row)
        view.forceLayout()
        // The rows a branch opens are in the tree at once; the table counts
        // them when it is laid out, which happens only when the walk reaches
        // the end of the rows it knows - not once per branch.
        for (let r = row + 1; view.rows < 2000; ++r) {
            if (r >= view.rows) {
                view.forceLayout()
                if (r >= view.rows)
                    break
            }
            if (view.depth(r) <= base)
                break
            if (!panel.rowHasChildren(view, r) || view.isExpanded(r))
                continue
            if (isRangePath(pathOfRow(view, r)) && model.rowCount(view.index(r, 0)) === 0)
                continue
            view.expand(r)
        }
        view.forceLayout()
    }
    function collapseUnder(view, row) {
        if (row < 0 || row >= view.rows)
            return
        const path = pathOfRow(view, row)
        view.collapseRecursively(row)
        memory.forgetUnder(memoryScope, view.section, path)
        memory.note(memoryScope, view.section, path, false)
    }
    // Back to the defaults: the root open, everything else folded.
    function collapseAll(view) {
        view.noteBusy = true
        for (let r = view.rows - 1; r >= 0; --r)
            if (view.isExpanded(r))
                view.collapse(r)
        view.noteBusy = false
        memory.forgetTable(memoryScope, view.section)
        applyDefaults(view)
    }
    // The rows open before the user chooses: a Field's root, a section's single branch.
    function applyDefaults(view) {
        if (view.rows === 0)
            return
        const opens = !view.headed ? rootOpenByDefault && panel.rowHasChildren(view, 0)
                                    : view.model.rowCount(view.rootIndex) === 1 && panel.rowHasChildren(view, 0)
        if (!opens || view.isExpanded(0))
            return
        const path = pathOfRow(view, 0)
        const known = memory.entries(memoryScope, view.section).filter(function(item) { return item.path === path })
        if (known.length > 0 && known[0].open === false)
            return
        view.noteBusy = true
        view.expand(0)
        view.noteBusy = false
    }
    // The definition table: only the Field's own row (row 0) is open.
    function openDefinitionRoot(view) {
        if (!view || !view.model)
            return
        view.noteBusy = true
        for (let r = view.rows - 1; r >= 1; --r)
            if (view.isExpanded(r))
                view.collapse(r)
        if (view.rows > 0 && rowHasChildren(view, 0) && !view.isExpanded(0))
            view.expand(0)
        view.noteBusy = false
        view.scheduleActive()
        view.forceLayout()
    }
    // After a model reset: defaults, then what the user had opened, shallowest
    // first; a path that no longer exists is dropped; last the current row -
    // only one the user made current (a click, a key): a restore never makes
    // one of its own, so a table shows no selection the user did not choose
    // (but the focus always shows: showFocus() below).
    function restoreFolds(view) {
        const model = view.model
        if (!view || !model)
            return
        // A table counts its rows when it is laid out, once per frame: lay
        // it out now, or the root would show closed for the frames until a
        // retry (the first Read of a struct Field showed its root alone).
        if (viewCaughtUp(view) && view.rows < model.rowCount(view.rootIndex))
            view.forceLayout()
        if (!viewCaughtUp(view) || view.rows < model.rowCount(view.rootIndex)) {
            // A table not shown yet, or not caught up with its model, has no
            // rows to open; try again when it has.
            if (view.restoreTries < 8) {
                ++view.restoreTries
                view.restoreRetry.restart()
            }
            return
        }
        view.restoreTries = 0
        view.noteBusy = true
        applyDefaults(view)
        if (typeof model.indexOfPath === "function") {
            for (const item of memory.entries(memoryScope, view.section)) {
                const index = model.indexOfPath(item.path)
                if (!index || !index.valid) {
                    memory.forgetUnder(memoryScope, view.section, item.path)
                    continue
                }
                const row = view.rowAtIndex(index)
                if (row < 0)
                    continue
                if (item.open && !view.isExpanded(row) && panel.rowHasChildren(view, row))
                    view.expand(row)
                else if (!item.open && view.isExpanded(row))
                    view.collapse(row)
            }
            const index = memory.hasCurrent(memoryScope, view.section)
                ? model.indexOfPath(memory.currentPath(memoryScope, view.section)) : undefined
            if (index && index.valid) {
                const row = view.rowAtIndex(index)
                // Rows opened just now are counted when the table is laid out:
                // without it the row, and the focus on it, were lost now and then.
                if (row >= view.rows)
                    view.forceLayout()
                if (row >= 0)
                    setCurrentRow(view, row)
            }
        }
        view.noteBusy = false
        view.showFocus()
        view.scheduleActive()
    }
    // A response row has Properties only where the backend declares something
    // of it (replyProperties(row).declared); a Field's value where there are
    // declarations.
    function hasProperties(view, row) {
        if (!view || !panel.valuesModel || !panel.details)
            return false
        if (view.section !== "response")
            return !!panel.declarations
        const model = panel.responsesModel
        const rowPath = row >= 0 && model && typeof model.pathOf === "function" ? model.pathOf(view.modelIndex(Qt.point(0, row))) : ""
        return panel.details.replyProperties(rowPath).declared === true
    }
    // A value's properties beside its row (VL-3g): what its device declares.
    function showProperties(view, row) {
        if (row < 0 || !hasProperties(view, row))
            return false
        const reply = view.section === "response"
        const values = reply ? panel.responsesModel : panel.valuesModel
        const index = view.modelIndex(Qt.point(0, row))
        const rowPath = values && typeof values.pathOf === "function" ? values.pathOf(index) : ""
        const path = panel.details.path(rowPath)
        const facts = reply ? panel.details.replyProperties(rowPath) : panel.declarations.properties(path)
        const item = view.itemAtCell(Qt.point(0, row))
        // A reply's value is named for reading: no path of the one grammar
        // names it, so there is none to copy.
        if (reply) {
            facts.path = item && typeof item.pathText === "string" ? item.pathText : rowPath
            facts.nameOnly = true
        }
        facts.typeText = item && typeof item.cellType === "string" ? item.cellType : ""
        facts.beyondWords = item && item.valueItem && item.valueItem.outOfRange === true
                            && typeof item.valueItem.beyondWords === "string" ? item.valueItem.beyondWords : ""
        valueProperties.value = facts
        valueProperties.returnTo = view
        const at = item ? item.mapToItem(panel, 0, item.height) : Qt.point(0, 0)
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
        property var returnTo: null
        onClosedBack: if (returnTo) returnTo.forceActiveFocus()
    }
    // Keys for a tree table (spec E); true when the key was taken.
    function treeKey(view, event) {
        if (view.showByKey(event))
            return true
        const row = view.currentIndexRow()
        // A grid row (DT-1): Left and Right move between its cells; Left
        // from the first goes to the array, as from any element.
        const gridItem = row >= 0 ? view.itemAtCell(Qt.point(0, row)) : null
        if (gridItem && gridItem.isGrid === true && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            const last = gridItem.gridCount - 1
            const at = Math.min(view.gridColumn, last)
            if (event.key === Qt.Key_Right) {
                view.gridColumn = Math.min(at + 1, last)
                return true
            }
            if (event.key === Qt.Key_Left) {
                if (at > 0)
                    view.gridColumn = at - 1
                else
                    setCurrentRow(view, parentRow(view, row))
                return true
            }
            if (event.key === Qt.Key_Home) {
                view.gridColumn = 0
                return true
            }
            if (event.key === Qt.Key_End) {
                view.gridColumn = last
                return true
            }
        }
        // The keys every tree shares (TreeKeys.js), as in the Device tree:
        // Home and End; Right opens, then steps in, Left folds, then steps
        // out; "*" and "-" open and fold everything under the row; Enter folds
        // a branch (a value's Enter opens its cell, openCurrent()); Ctrl+C and
        // Alt+Shift+C copy the row's path; the Menu key or Shift+F10 opens the
        // row's actions; Alt+Enter its properties.
        if (TreeKeys.handle(event, treeAdapter(view, row)))
            return true
        if (row >= 0 && event.key === Qt.Key_F2 && panel.rowHasChildren(view, row))
            return true
        return false
    }
    // A tree table as TreeKeys.js and the row's menu take it.
    function treeAdapter(view, row) {
        return {
            rows: view.rows,
            current: row,
            setCurrent: r => setCurrentRow(view, r),
            hasChildren: r => panel.rowHasChildren(view, r),
            expanded: r => view.isExpanded(r),
            expand: r => view.expand(r),
            collapse: r => view.collapse(r),
            parent: r => parentRow(view, r),
            expandUnder: r => expandUnder(view, r),
            collapseUnder: r => collapseUnder(view, r),
            collapseAll: () => collapseAll(view),
            openMenu: r => { openMenu(view, r); return true },
            copyPath: r => {
                const path = copyablePath(view, r)
                if (path.length > 0)
                    Clipboard.setText(path)
                return path.length > 0
            },
            properties: r => panel.showProperties(view, r)
        }
    }
    // The bare value of a row, exact enough to be written back to the same
    // bits (DE-2): never a text cut or rounded for the screen, no unit. None
    // for a dash and a branch; a grid row's is its current cell's.
    QtObject {
        id: bareValue
        function of(view, row) {
            const item = view ? view.itemAtCell(Qt.point(0, row)) : null
            if (!item)
                return ""
            if (item.isGrid === true) {
                const element = item.gridCells[Math.min(view.gridColumn, item.gridCount - 1)]
                return element && element.value !== "\u2013" ? String(element.editorText) : ""
            }
            const cell = item.valueItem
            if (!cell || cell.isAggregate !== false || item.cellValue === "\u2013" || typeof item.editorText !== "string")
                return ""
            return item.editorText
        }
    }
    // A value row's whole path in the one grammar (adc/Config.Gain[2]), as
    // every window copies one (NT-1); "" on the rows of a request or a reply,
    // which name no endpoint.
    function copyablePath(view, row) {
        const cell = view ? view.itemAtCell(Qt.point(0, row)) : null
        const path = cell && typeof cell.pathText === "string" ? cell.pathText : ""
        return path.indexOf(": ") >= 0 ? "" : path
    }
    // "Show as a picture" was chosen on an array of numbers, or on a number of
    // one: the host shows the array at path, in a TelemetryArrayPanel. The menu
    // has the item only while somebody listens. May still change.
    signal arrayPictureRequested(string path)
    // Opens the row's menu in it: at x and y, else under its start.
    function openMenu(view, row, x, y) {
        rowMenu.view = view
        rowMenu.row = row
        rowMenu.path = copyablePath(view, row)
        rowMenu.arrayPath = rowMenu.pictureOf(panel, rowMenu.path)
        rowMenu.bare = bareValue.of(view, row)
        // The device's default for the value (VL-1): offered where it is
        // declared, enabled where the value may change and differs from it.
        const cell = view ? view.itemAtCell(Qt.point(0, row)) : null
        rowMenu.defaultText = cell && typeof cell.defaultText === "string" ? cell.defaultText : ""
        rowMenu.defaultWords = cell && typeof cell.defaultWords === "string" && cell.defaultWords.length > 0
            ? cell.defaultWords : rowMenu.defaultText
        rowMenu.canReset = rowMenu.defaultText.length > 0 && !!cell && cell.editable === true && !panel.changesOff
            && !panel.providerBusy && cell.editorText !== rowMenu.defaultText
        // A branch or the root: its values' defaults at once (VL-3e R2).
        const values = panel.valuesModel
        const index = view && values ? view.modelIndex(Qt.point(0, row)) : null
        rowMenu.branchRow = !!index && !!values && values.hasChildren(index)
        rowMenu.valuePath = rowMenu.branchRow && typeof values.pathOf === "function" ? values.pathOf(index) : ""
        const under = rowMenu.branchRow && panel.details
            ? panel.details.defaultsUnder(rowMenu.valuePath) : ({ declared: 0, differing: 0 })
        rowMenu.defaultsDeclared = under.declared || 0
        rowMenu.defaultsDiffering = under.differing || 0
        rowMenu.hasProperties = hasProperties(view, row)
        rowMenu.openAt(cell || view, x, y, treeAdapter(view, row), row)
    }
    // Puts the device's default into the value: Details' draft ("Edited, not
    // applied", nothing sent until Apply) or the Batch item's value.
    function resetToDefault(view, row, text) {
        if (!view || text.length === 0 || !panel.details)
            return false
        const index = view.modelIndex(Qt.point(0, row))
        const values = panel.valuesModel
        // As the line under the table does it, so that its Undo takes it back;
        // a backend may take single texts only.
        return typeof values.pathOf === "function" && defaultsBar.reset(values.pathOf(index)) > 0
            || panel.details.setScalarText(index, text)
    }
    RowMenu {
        id: rowMenu
        objectName: "detailsRowMenu"
        property var view: null
        property int row: -1
        property string path: ""
        // The array of numbers the row is, or is in; "" with none.
        property string arrayPath: ""
        // The row's value as its editor takes it; "" where it has none.
        property string bare: ""
        property string defaultText: ""
        property string defaultWords: ""
        property bool canReset: false
        // A branch's or the root's values that declare a default (VL-3e R2):
        // how many, and how many differ from it.
        property string valuePath: ""
        property int defaultsDeclared: 0
        property int defaultsDiffering: 0
        property bool branchRow: false
        propertiesName: "detailsProperties"
        onPropertiesRequested: panel.showProperties(rowMenu.view, rowMenu.row)
        RowMenuItem {
            objectName: "detailsPicture"
            offered: rowMenu.arrayPath.length > 0
            text: qsTr("Show as a picture")
            onTriggered: panel.arrayPictureRequested(rowMenu.arrayPath)
        }
        RowMenuItem {
            objectName: "detailsResetDefault"
            offered: rowMenu.defaultText.length > 0
            able: rowMenu.canReset
            text: qsTr("Reset to default (%1)").arg(rowMenu.defaultWords)
            onTriggered: panel.resetToDefault(rowMenu.view, rowMenu.row, rowMenu.defaultText)
        }
        RowMenuItem {
            objectName: "detailsResetDefaults"
            offered: rowMenu.branchRow && rowMenu.defaultsDeclared > 0
            able: rowMenu.defaultsDiffering > 0 && !panel.changesOff && !panel.providerBusy
            // How many, when there is one to reset: never "Reset 0 values".
            text: rowMenu.defaultsDiffering > 1 ? qsTr("Reset %Ln values to their defaults", "", rowMenu.defaultsDiffering)
                : rowMenu.defaultsDiffering === 1 ? qsTr("Reset 1 value to its default")
                                                  : qsTr("Reset values to their defaults")
            onTriggered: {
                if (panel.details)
                    defaultsBar.reset(rowMenu.valuePath)
            }
        }
        RowMenuSeparator {}
        RowMenuItem {
            objectName: "detailsCopyValue"
            offered: rowMenu.bare.length > 0
            text: qsTr("Copy value")
            onTriggered: Clipboard.setText(rowMenu.bare)
        }
        RowMenuItem {
            objectName: "treeMenuCopyPath"
            offered: rowMenu.path.length > 0
            text: qsTr("Copy path") + "\t" + qsTr("Alt+Shift+C")
            onTriggered: Clipboard.setText(rowMenu.path)
        }
    }

    // A tree table: the house tree with one indent step for the whole table
    // (spec C), the current branch's guide, and the fold memory's hooks. It
    // takes its whole height and never scrolls: the pane does.
    // A value's cell in either table. Its unit slot is never narrower than its
    // own unit, and the panel's widest once every cell has said its own, again
    // after the tables are cleared for another endpoint: the digits of a
    // request and of its response end at one x.
    component DetailValue: ValueCell {
        id: measuredValue
        // A value that can be changed looks like a field at rest: the box the
        // open editor has, a little wider than the column on both sides, so
        // neither a long number nor an enum's words touch it. No room of its
        // own, so nothing moves with it.
        property bool framed: false
        Rectangle {
            objectName: "valueFrame"
            visible: measuredValue.framed && !measuredValue.open
            z: -1
            x: -Type.tight
            y: 1
            width: measuredValue.width - measuredValue.unitSlot + 2 * Type.tight
            height: Type.rowHeight - 2
            radius: Type.radius
            color: measuredValue.highlighted ? "transparent" : Theme.surfaceWindow
            border.width: 1
            border.color: measuredValue.highlighted ? Theme.selectedForeground : Theme.outline
        }
        property string path: ""
        onOpenChanged: if (open) editor.note(measuredValue, path)
        // A word ends where the digits end, in a table of values (DE-3).
        endAligned: form.compact
        unitWidth: Math.max(ownUnitWidth, form.compact ? columns.unitWidth : panel.widestUnit)
        onOwnUnitWidthChanged: if (ownUnitWidth > panel.widestUnit) panel.widestUnit = ownUnitWidth
        Component.onCompleted: if (ownUnitWidth > panel.widestUnit) panel.widestUnit = ownUnitWidth
        Connections {
            target: panel
            function onWidestUnitChanged() {
                if (measuredValue.ownUnitWidth > panel.widestUnit)
                    panel.widestUnit = measuredValue.ownUnitWidth
            }
        }
    }
    component DetailTree: TreeView {
        id: tree
        // value, request or response: the table's key in the fold memory.
        property string section: "value"
        // The table sits under a section heading, which is its root.
        property bool headed: false
        // Writes by the restore are not the user's.
        property bool noteBusy: false
        property int seenDeepest: 0
        // The cell a grid row's keys and editors are at (DT-1), kept as the
        // current row moves up and down.
        property int gridColumn: 0
        // The table takes Tab, so it says which table it is (S4-E).
        Accessible.role: Accessible.Tree
        Accessible.name: section === "request" ? qsTr("Request of %1").arg(panel.title)
                       : section === "response" ? qsTr("Response of %1").arg(panel.title)
                       : section === "value" ? qsTr("Values of %1").arg(panel.title)
                       : qsTr("Definition of %1").arg(panel.title)
        // The model this table took its root in; an object, so that writing it
        // re-evaluates nothing.
        readonly property var rooted: ({ model: null })
        // The root it takes. Outside a reset (the table is made, or is given
        // another model) the root's rows are fetched first: TreeView fetches
        // what is missing while it takes a root, and then lists it twice.
        function takenRoot(model, withHeading) {
            const root = panel.contentRoot(model, withHeading)
            if (rooted.model !== model) {
                rooted.model = model
                for (let rows = -1; root && root.valid && model.canFetchMore(root) && model.rowCount(root) !== rows;) {
                    rows = model.rowCount(root)
                    model.fetchMore(root)
                }
            }
            return root
        }
        property int restoreTries: 0
        readonly property Timer restoreRetry: Timer { interval: 40; onTriggered: panel.restoreFolds(tree) }
        onVisibleChanged: if (visible) rootFetch.restart()
        readonly property int modelDeepest: model && typeof model.deepest === "number" ? model.deepest - (headed ? 1 : 0) : -1
        readonly property int deepest: Math.max(0, modelDeepest >= 0 ? modelDeepest : seenDeepest)
        // A window over its rows (Details layout §2's fallback, chosen by
        // check 15: a table of 2,000 rows at its whole height took seconds
        // to draw): as tall as the part of its slot the pane shows, moved
        // and scrolled with the pane, so only the rows in view have
        // delegates. The slot (its parent) is as tall as all the rows; the
        // pane's scroll is the only one. windowTop: the slot's top in the
        // pane's content.
        property real windowTop: 0
        readonly property real windowStart: Math.max(0, Math.min(bodyScroll.contentY - windowTop, contentHeight - height))
        width: parent ? parent.width : 0
        y: windowStart
        height: Math.max(0, Math.min(Math.max(contentHeight, Type.rowHeight), bodyScroll.height))
        onWindowStartChanged: contentY = windowStart
        onContentYChanged: if (Math.abs(contentY - windowStart) > 0.5) contentY = windowStart
        animate: false
        interactive: false
        clip: false
        alternatingRows: false
        contentWidth: width
        columnWidthProvider: function() { return tree.width }
        // One step for every row of the table: 16 px while the deepest level
        // keeps 80 px for its name, then evenly less, to 8 px.
        property real step: Type.indent
        property int activeLevel: -1
        property int activeFrom: 0
        property int activeTo: -1
        function updateStep() {
            // Every name whole at whole indents: nothing to give way for.
            if (form.compact && panel.nameEnd(width) >= columns.nameNeed) {
                step = Type.indent
                return
            }
            // The deepest name's room less its glyph's slot (the kinds design, F).
            const room = panel.nameEnd(width) - (Type.padding + Type.indent) - 6 * Type.bodyPixels
                       - Type.iconSize - Type.spacing
            step = deepest === 0 ? Type.indent
                : Math.max(Math.floor(Type.indent / 2), Math.min(Type.indent, Math.floor(room / deepest)))
        }
        function noteDepth(depth) { if (depth > seenDeepest) seenDeepest = depth }
        function currentIndexRow() {
            const index = selectionModel ? selectionModel.currentIndex : undefined
            return index && index.valid ? rowAtIndex(index) : -1
        }
        // Timers, not Qt.callLater: the table may be gone by the next turn.
        Timer { id: activeTimer; interval: 0; onTriggered: tree.updateActive() }
        Timer { id: stepTimer; interval: 0; onTriggered: tree.updateStep() }
        function scheduleActive() { activeTimer.restart() }
        function updateActive() {
            const span = TreeBranch.span(tree, currentIndexRow(), row => panel.rowHasChildren(tree, row),
                                         row => panel.parentRow(tree, row))
            activeLevel = span ? span.level : -1
            activeFrom = span ? span.from : 0
            activeTo = span ? span.to : -1
        }
        onWidthChanged: {
            updateStep()
            Qt.callLater(function() { if (tree) tree.forceLayout() })
        }
        onDeepestChanged: updateStep()
        Component.onCompleted: updateStep()
        Connections { target: Type; function onBodyChanged() { stepTimer.restart() } }
        Connections { target: Type; function onRowHeightChanged() { Qt.callLater(function() { if (tree) tree.forceLayout() }) } }
        // The columns settle as values are measured: valueSeen and typeSeen only grow.
        Connections {
            target: panel
            function onColumnEpochChanged() { stepTimer.restart() }
            function onValueSeenChanged() { stepTimer.restart() }
            function onTypeSeenChanged() { stepTimer.restart() }
        }
        Connections { target: tree.selectionModel; function onCurrentChanged() { tree.scheduleActive()
            if (!tree.noteBusy && tree.section.length > 0) {
                const row = tree.currentIndexRow()
                if (row >= 0)
                    panel.memory.noteCurrent(panel.memoryScope, tree.section, panel.pathOfRow(tree, row))
            }
            if (!tree.noteBusy)
                panel.ensureVisible(tree, tree.currentIndexRow()) } }
        // Tab into a table with no current row makes its first row current,
        // so the focus shows at once (WCAG 2.4.7); a click makes its own row.
        onActiveFocusChanged: {
            if (!activeFocus)
                unshown = false
            showFocus()
        }
        // Again once rows made anew stand under a focus that stayed (DE-3).
        function showFocus() {
            if (activeFocus && !unshown && rows > 0 && currentIndexRow() < 0)
                firstRow.restart()
        }
        // The focus of a button that was clicked, not reached by the keys: no
        // row is made current for it until a key is pressed. An arrow then
        // stops at the first row; true when it did.
        property bool unshown: false
        function showByKey(event) {
            if (!unshown || rows === 0 || currentIndexRow() >= 0 || (event.modifiers & ~(Qt.KeypadModifier | Qt.ShiftModifier))
                || [Qt.Key_Shift, Qt.Key_Control, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr].indexOf(event.key) >= 0)
                return false
            unshown = false
            panel.setCurrentRow(tree, 0)
            return [Qt.Key_Up, Qt.Key_Down, Qt.Key_PageUp, Qt.Key_PageDown].indexOf(event.key) >= 0
        }
        Timer {
            id: firstRow
            interval: 0
            onTriggered: if (tree.activeFocus && tree.rows > 0 && tree.currentIndexRow() < 0) panel.setCurrentRow(tree, 0)
        }
        onRowsChanged: scheduleActive()
        // Nothing stays open across a reset: the table's expanded set would
        // outlive the rows it was made for and show a section's rows twice.
        // What the user had open is kept by path and opened again afterwards.
        // Nor does a row stay drawn: after a reset the table deletes every
        // row's delegate a turn later, and a frame drawn in between showed
        // them beside the rows made after it (DT-2). They are hidden now. The
        // rows kept for reuse are hidden with them, and the table does not
        // show such a row again: DetailRow does when it is reused.
        Connections {
            target: tree.model
            ignoreUnknownSignals: true
            function onModelAboutToBeReset() {
                tree.noteBusy = true
                for (let r = tree.rows - 1; r >= 0; --r)
                    if (tree.isExpanded(r))
                        tree.collapse(r)
                tree.noteBusy = false
                for (const child of tree.contentItem.children)
                    if (child.visible && child.treeView === tree) {
                        child.visible = false
                        child.aside = true
                    }
            }
        }

        onExpanded: function(row, depth) {
            scheduleActive()
            if (noteBusy)
                return
            // The row and every branch now open under it.
            const base = tree.depth(row)
            panel.memory.note(panel.memoryScope, section, panel.pathOfRow(tree, row), true)
            for (let r = row + 1; r < rows && tree.depth(r) > base; ++r)
                if (isExpanded(r))
                    panel.memory.note(panel.memoryScope, section, panel.pathOfRow(tree, r), true)
        }
        onCollapsed: function(row, recursively) {
            scheduleActive()
            if (noteBusy)
                return
            const path = panel.pathOfRow(tree, row)
            if (recursively)
                panel.memory.forgetUnder(panel.memoryScope, section, path)
            panel.memory.note(panel.memoryScope, section, path, false)
        }
    }

    // One row of the family (spec A): Name, Value and Type at the same x at
    // every depth, striped, 22 px tall unless a cell's caption follows; the
    // house tree's chevron and indent guides left of the name.
    component DetailRow: TreeViewDelegate {
        id: cellRow
        property string cellName: ""
        property string cellType: ""
        property string cellValue: ""
        property string editorText: ""
        property string cellHint: ""
        // The range column's text (DE-2); an open array says its range on a
        // line under its name instead, its column's room being the offsets'.
        property string rangeText: ""
        readonly property bool arrayRange: gridParent && expanded && rangeText.length > 0 && valueHint.length > 0
        readonly property bool typeGone: cellType.length > 0 && !panel.typeShown(width)
        readonly property bool rangeGone: rangeText.length > 0 && !arrayRange && !ranges.shown(width)
        // The row's path under the table's first level, and the words before it.
        property string cellPath: ""
        property string pathPrefix: ""
        // The Field's root row; Regular as every row (the Device tree design, 18 Nov 2026).
        property bool container: false
        // A value not yet sent: the accent line at the row's left.
        property bool unsent: false
        property int unsentCount: 0
        property string unsentWords: ""
        // What a folded branch shows, for the accessible description.
        readonly property string summaryShown: valueItem && typeof valueItem.summaryShown === "string" ? valueItem.summaryShown : ""
        property Component valueComponent
        // DT-1: a grid row's cells (ValueModel's GridCellsRole), and how one
        // takes text: function(index, text), function(index, text) for the
        // device's refusal, function(index, text, direction) for its step.
        property var gridCells: []
        property var cellSetText: null
        property var cellLimitsCheck: null
        property var cellStepText: null
        property bool cellsLocked: false
        readonly property bool isGrid: gridCells.length > 0
        // A grid row's values are from before the device changed.
        property bool cellStale: false
        // An array whose rows are grid rows: open, it carries their offsets.
        property bool gridParent: false
        property int gridItems: 0
        readonly property int gridCount: gridCells.length
        readonly property var gridItem: gridLoader.item
        // Opens a cell's editor; false when it takes no text now.
        function beginCell(index) {
            if (!gridLoader.item)
                return false
            if (treeView)
                treeView.gridColumn = index
            return gridLoader.item.begin(index)
        }
        // The row tooltip's name, so a host's check can find it per tree.
        property string toolTipName: ""
        readonly property var valueItem: valueCell.item
        readonly property var tree: treeView
        readonly property real step: treeView && typeof treeView.step === "number" ? treeView.step : Type.indent
        // Where the kind's glyph and the name start, and where the chevron
        // goes: past the hard cap a name keeps its floor (Type.nameFloor, its
        // first characters), the glyph's slot before it (the kinds design, F).
        readonly property real glyphSlot: Type.iconSize + Type.spacing
        readonly property real nameIndent: Math.min(depth * step + Type.indent,
            Math.max(Type.indent, panel.nameEnd(width) - Type.nameFloor - glyphSlot - Type.padding))
        readonly property real chevronX: Type.padding + nameIndent - Type.indent
        readonly property real glyphX: Type.padding + nameIndent
        readonly property real nameX: glyphX + glyphSlot
        // What the row is, for its glyph: the model's kind, else from what it
        // holds (a model without the role).
        property string kind: ""
        // The name's text end, and the room a folded summary or an editor may take left of the value.
        readonly property real nameTextEnd: nameX + Math.min(nameLabel.implicitWidth, Math.max(0, panel.nameEnd(width) - nameX))
        readonly property real valueRoom: Math.max(0, panel.firstX(width) - Type.tight
            - (nameX + Math.min(nameLabel.implicitWidth, Type.bodyPixels * 3)))
        readonly property real restRoom: Math.max(0, panel.firstX(width) - (nameTextEnd + Type.columnGap))
        readonly property real captionRoom: Math.max(0, panel.firstX(width) - nameX)
        readonly property real captionRightRoom: Math.max(0, width - Type.padding - panel.valueX(width) - panel.valueWidth(width))
        indentation: Type.indent
        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
        // An array carrying its range line keeps its chevron beside its name.
        indicator: TreeChevron {
            row: cellRow
            x: cellRow.chevronX
            height: cellRow.arrayRange ? Type.rowHeight : cellRow.height
            y: cellRow.arrayRange ? 0 : Math.round((cellRow.height - height) / 2)
        }
        implicitWidth: treeView ? treeView.width : 0
        implicitHeight: Math.max(Type.rowHeight, cellRow.isGrid ? gridLoader.implicitHeight : valueCell.implicitHeight)
                        + (arrayRange ? arrayRangeLabel.implicitHeight : 0)
        // A grid row never opens: its elements are its cells (DT-1).
        onExpandedChanged: if (expanded && isGrid && treeView) treeView.collapse(row)
        text: cellName
        highlighted: current
        // The kind in words, as the glyph shows it (NT-1): the Field's own
        // row in the value and definition tables, else a member or an element.
        readonly property string kindWord: kind === "group" ? qsTr("group")
            : kind === "command" ? qsTr("Command")
            : kind === "service" ? qsTr("Service")
            : depth === 0 && treeView && (treeView.section === "value" || treeView.section === "") ? qsTr("Field")
            : cellName.startsWith("[") ? qsTr("element")
            : qsTr("member")
        Accessible.role: Accessible.TreeItem
        Accessible.name: qsTr("%1, %2").arg(cellName).arg(kindWord)
        Accessible.expandable: hasChildren
        Accessible.expanded: expanded
        // What holds the cell, by its last "." or "[": "Calib.Phase[2]" is in
        // "Calib.Phase", "Config.Gain" in "Config".
        readonly property int parentEnd: Math.max(cellPath.lastIndexOf("."), cellPath.lastIndexOf("["))
        // The device's declarations of the value (VL-3a): its unit spoken
        // with it, the range line, and the words of a reading past it.
        readonly property string valueUnit: valueItem && typeof valueItem.unit === "string" ? valueItem.unit : ""
        readonly property string valueHint: valueItem && typeof valueItem.limitsHint === "string" ? valueItem.limitsHint : ""
        readonly property string valueBeyond: valueItem && valueItem.outOfRange === true
                                              && typeof valueItem.beyondWords === "string" ? valueItem.beyondWords : ""
        readonly property string spokenValue: cellValue === "\u2013"
            ? (valueUnit.length > 0 ? qsTr("not read, unit %1").arg(valueUnit) : qsTr("not read"))
            : valueUnit.length > 0 && cellValue.length > 0 ? qsTr("%1 %2").arg(cellValue).arg(valueUnit) : cellValue
        readonly property string accessibleText: [cellType, summaryShown.length > 0 ? summaryShown : spokenValue,
            depth >= 1 && parentEnd > 0 ? qsTr("in %1").arg(cellPath.substring(0, parentEnd)) : "",
            unsentWords, valueBeyond, cellHint, valueHint].filter(function(part) { return part.length > 0 }).join("\n")
        Accessible.description: accessibleText
        readonly property real measuredValue: {
            const shown = valueCell.item && typeof valueCell.item.textWidth === "number" ? valueCell.item.textWidth : 0
            // A value not read or returned yet keeps the column it will need.
            return cellValue === "\u2013" && shown > 0
                ? Math.max(shown, Math.ceil(digitMetrics.advanceWidth("0".repeat(typeRoom.chars(cellType)))) + valueCell.item.unitSlot)
                : shown
        }
        FontMetrics { id: digitMetrics; font.family: Type.fixedFamily; font.pixelSize: Type.bodyPixels }
        // A row the table keeps for reuse still holds another endpoint's texts:
        // it measures nothing until it is used.
        property bool aside: false
        TableView.onPooled: aside = true
        function noteMeasured() {
            if (aside)
                return
            if (!isGrid)
                form.names = Math.max(form.names, nameX + Math.ceil(nameLabel.implicitWidth))
            if (valueCell.item)
                panel.noteValue(measuredValue, valueCell.item.numeric === true)
            // The type in both forms, again after the columns are forgotten.
            panel.noteType(Math.ceil(typeFullMetrics.advanceWidth))
            panel.noteShortType(Math.ceil(typeShortMetrics.advanceWidth))
            if (treeView && typeof treeView.noteDepth === "function")
                treeView.noteDepth(depth)
        }
        onMeasuredValueChanged: noteMeasured()
        Component.onCompleted: noteMeasured()
        TableView.onReused: {
            // Hidden with the others at a reset while it waited for its use.
            visible = true
            aside = false
            noteMeasured()
        }
        readonly property int epoch: panel.columnEpoch
        onEpochChanged: noteMeasured()
        // The row, or its whole panel and the names in it, may be gone by the
        // next turn of the event loop.
        onImplicitHeightChanged: Qt.callLater(function() {
            if (!cellRow || !cellRow.treeView)
                return
            cellRow.treeView.forceLayout()
            if (cellRow.gridItem && cellRow.gridItem.editorOpen && typeof editor !== "undefined" && editor) {
                editor.grown = cellRow
                editor.showLine()
            }
        })
        // A cell's editor opened below the fold: the pane brings it in.
        Connections {
            target: cellRow.valueItem
            ignoreUnknownSignals: true
            function onOpenChanged() {
                if (cellRow.valueItem && cellRow.valueItem.open === true)
                    panel.ensureVisible(cellRow.treeView, cellRow.row)
            }
        }
        // The full path, after 700 ms, on a nested row or an elided name.
        readonly property string pathText: {
            if (cellPath.length === 0)
                return pathPrefix
            const glue = cellPath.charAt(0) === "[" || pathPrefix.endsWith(": ") ? "" : "."
            return pathPrefix + glue + cellPath
        }
        HoverHandler { id: nameHover }
        PlainToolTip {
            objectName: cellRow.toolTipName
            delay: 700
            visible: nameHover.hovered && cellRow.pathText.length > 0
                     && (cellRow.depth >= 1 || nameLabel.truncated || cellRow.typeGone || cellRow.rangeGone
                         || arrayRangeLabel.truncated)
            // What a column that gave way held is said here (DE-2).
            text: [cellRow.pathText, cellRow.typeGone && cellRow.cellHint.indexOf(cellRow.cellType) < 0
                       ? cellRow.cellType : "", cellRow.cellHint, cellRow.valueHint]
                .filter(function(part) { return part.length > 0 }).join("\n")
        }
        background: Rectangle {
            objectName: "detailRowFill"
            color: cellRow.highlighted
                ? (cellRow.treeView && cellRow.treeView.activeFocus ? Theme.stateSelected : Theme.stateSelectedInactive)
                : cellRow.hovered ? Theme.stateHover
                : cellRow.row % 2 === 1 ? Theme.surfaceAlternate : "transparent"
            // Indent guides, as every tree draws them (NT-1).
            TreeGuides {
                anchors.fill: parent
                depth: cellRow.depth
                origin: Type.padding
                step: cellRow.step
                limit: cellRow.chevronX
                activeLevel: cellRow.treeView ? cellRow.treeView.activeLevel : -1
                inBranch: !!cellRow.treeView && cellRow.row >= cellRow.treeView.activeFrom
                          && cellRow.row <= cellRow.treeView.activeTo
            }
        }
        // A folded branch carries the mark when any value under it is unsent.
        Rectangle {
            objectName: "unsentMark"
            width: 2; height: parent.height
            color: Theme.accent
            visible: cellRow.unsent && (!cellRow.hasChildren || !cellRow.expanded)
            Accessible.ignored: true
        }
        Rectangle {
            objectName: "detailFocusRing"
            anchors.fill: parent; color: "transparent"
            border.width: 2; border.color: Theme.focusRing
            visible: cellRow.current && cellRow.treeView && cellRow.treeView.activeFocus
            Accessible.ignored: true
        }
        // A right-click opens the row's menu on the row.
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: eventPoint => {
                panel.setCurrentRow(cellRow.treeView, cellRow.row)
                panel.openMenu(cellRow.treeView, cellRow.row, eventPoint.position.x, eventPoint.position.y)
            }
        }
        contentItem: Item {
            // What the row is, in its own slot after the chevron's (the kinds
            // design, F): {} a struct, [] an array, a ring a value.
            // An open array's offsets over its grid rows' cells (DT-1), laid out
            // as they are: where a cell's index is read, never counted.
            Loader {
                id: offsetsLoader
                objectName: "gridOffsetsLoader"
                active: cellRow.gridParent && cellRow.expanded
                readonly property real childNameX: Type.padding + Math.min((cellRow.depth + 1) * cellRow.step + Type.indent,
                    Math.max(Type.indent, panel.nameEnd(cellRow.width) - Type.nameFloor - cellRow.glyphSlot - Type.padding))
                    + cellRow.glyphSlot
                readonly property real endX: ranges.gridEnd(cellRow.width)
                readonly property real startX: Math.min(panel.valueX(cellRow.width), childNameX + panel.widestGridIndex + Type.columnGap,
                                                        endX - (item ? item.needed : 0))
                x: startX
                width: Math.max(0, endX - startX)
                sourceComponent: GridCells {
                    objectName: "gridOffsets"
                    offsets: true
                    offsetCount: Math.max(1, Math.min(8, cellRow.gridItems))
                    font: nameLabel.font
                    sharedWidest: panel.widestGridCell
                    unitWidth: panel.widestUnit
                    highlighted: cellRow.highlighted
                }
            }
            KindIcon {
                // A grid row's index says what it is (DT-1).
                visible: !cellRow.isGrid
                x: cellRow.glyphX
                y: (Type.rowHeight - height) / 2
                kind: cellRow.kind
                color: cellRow.highlighted && cellRow.treeView && cellRow.treeView.activeFocus
                       ? Theme.selectedForeground : Theme.textSecondary
            }
            Label {
                id: nameLabel
                objectName: "detailCellName"
                x: cellRow.nameX
                width: Math.max(0, panel.nameEnd(cellRow.width) - x)
                height: Type.rowHeight
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText; text: cellRow.cellName; elide: Text.ElideMiddle
                font.weight: Type.bodyWeight
                // A grid row's index locates its values: quieter than they are.
                color: cellRow.highlighted ? Theme.selectedForeground : cellRow.isGrid ? Theme.textSecondary : Theme.textPrimary
                onImplicitWidthChanged: if (cellRow.isGrid && implicitWidth > panel.widestGridIndex) panel.widestGridIndex = implicitWidth
                Component.onCompleted: if (cellRow.isGrid && implicitWidth > panel.widestGridIndex) panel.widestGridIndex = implicitWidth
            }
            Loader {
                id: valueCell
                x: panel.valueX(cellRow.width)
                width: panel.valueWidth(cellRow.width)
                active: !cellRow.isGrid
                visible: !offsetsLoader.active
                sourceComponent: cellRow.valueComponent
            }
            // A grid row's cells (DT-1): from a slot as wide as the table's
            // widest index to the value column's end.
            Loader {
                id: gridLoader
                objectName: "gridCellsLoader"
                active: cellRow.isGrid
                // A single number wider than that room takes the name's spare
                // room, as an ordinary value's editor does: never cut.
                readonly property real endX: ranges.gridEnd(cellRow.width)
                readonly property real startX: Math.max(cellRow.nameTextEnd + Type.columnGap,
                    Math.min(panel.valueX(cellRow.width), cellRow.nameX + panel.widestGridIndex + Type.columnGap,
                             endX - (item ? item.needed : 0)))
                x: startX
                width: Math.max(0, endX - startX)
                sourceComponent: GridCells {
                    objectName: "gridCells"
                    cells: cellRow.gridCells
                    font: nameLabel.font
                    sharedWidest: panel.widestGridCell
                    indexX: cellRow.nameX - gridLoader.x
                    captionWidth: Math.max(0, cellRow.width - Type.padding - cellRow.nameX)
                    // A Service's response may hold an array of the same path.
                    refusal: cellRow.cellSetText !== null ? unsaid.gridWords(cellRow.cellPath) : ""
                    onRefused: function(words) { unsaid.noteGrid(cellRow.cellPath, words) }
                    onMeasured: function(width) { if (width > panel.widestGridCell) panel.widestGridCell = width }
                    column: cellRow.treeView ? Math.min(cellRow.treeView.gridColumn, cellRow.gridCount - 1) : -1
                    active: cellRow.current && !!cellRow.treeView && cellRow.treeView.activeFocus
                    highlighted: cellRow.highlighted
                    locked: cellRow.cellsLocked
                    stale: cellRow.cellStale
                    roomChars: function(element) { return typeRoom.chars(element.typeText, element.editorChoices) }
                    unit: cellRow.gridCount > 0 && typeof cellRow.gridCells[0].unit === "string" ? cellRow.gridCells[0].unit : ""
                    unitWidth: panel.widestUnit
                    reducedMotion: panel.reducedMotion
                    onOpenCellChanged: if (openCell) editor.note(openCell, cellRow.cellPath)
                    setText: cellRow.cellSetText
                    limitsCheck: cellRow.cellLimitsCheck
                    stepText: cellRow.cellStepText
                    onPicked: function(index) {
                        panel.setCurrentRow(cellRow.treeView, cellRow.row)
                        if (cellRow.treeView)
                            cellRow.treeView.gridColumn = index
                    }
                    onTabbed: function(index, forward) {
                        const next = index + (forward ? 1 : -1)
                        if (next >= 0 && next < cellRow.gridCount && cellRow.beginCell(next))
                            return
                        panel.openNext(cellRow.treeView, cellRow.row, forward)
                    }
                    onFinished: function(byKey) {
                        if (panel.details)
                            panel.details.closeValue()
                        if (byKey && cellRow.treeView)
                            cellRow.treeView.forceActiveFocus()
                    }
                }
            }
            Label {
                objectName: "detailCellRange"
                x: ranges.x("range", cellRow.width)
                width: ranges.width(cellRow.width)
                height: Type.rowHeight
                visible: ranges.shown(cellRow.width) && !cellRow.isGrid
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: cellRow.arrayRange ? "" : cellRow.rangeText
                font.family: Type.fixedFamily
                font.pointSize: Type.caption
                color: cellRow.highlighted ? Theme.selectedForeground : Theme.textSecondary
                Accessible.ignored: true
            }
            Label {
                id: arrayRangeLabel
                objectName: "detailArrayRange"
                x: cellRow.nameX
                y: Type.rowHeight
                width: Math.max(0, cellRow.width - Type.padding - x)
                visible: cellRow.arrayRange
                textFormat: Text.PlainText
                text: cellRow.valueHint
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: cellRow.highlighted ? Theme.selectedForeground : Theme.textSecondary
                Accessible.ignored: true
            }
            // A named type in two tones, "…::" while the column gives its
            // scopes way (the review's 14.2).
            TypeLabel {
                id: typeCellLabel
                objectName: "detailCellType"
                x: panel.typeX(cellRow.width)
                width: panel.typeWidth(cellRow.width)
                height: Type.rowHeight
                visible: panel.typeShown(cellRow.width)
                verticalAlignment: Text.AlignVCenter
                typeText: cellRow.cellType
                shortScopes: panel.typeScopesCut(cellRow.width)
                nameColor: cellRow.highlighted ? Theme.selectedForeground : Theme.textSecondary
                scopeColor: cellRow.highlighted ? Theme.selectedForeground : Theme.textMuted
                // Both forms measured, shown or not.
                TextMetrics {
                    id: typeFullMetrics
                    font: typeCellLabel.font
                    text: cellRow.cellType
                    onAdvanceWidthChanged: panel.noteType(Math.ceil(advanceWidth))
                    Component.onCompleted: panel.noteType(Math.ceil(advanceWidth))
                }
                TextMetrics {
                    id: typeShortMetrics
                    font: typeCellLabel.font
                    text: typeCellLabel.cut(cellRow.cellType)
                    onAdvanceWidthChanged: panel.noteShortType(Math.ceil(advanceWidth))
                    Component.onCompleted: panel.noteShortType(Math.ceil(advanceWidth))
                }
                HoverHandler { id: typeHover }
                PlainToolTip {
                    visible: typeHover.hovered && (typeCellLabel.truncated || typeCellLabel.cutShown)
                    text: cellRow.cellType
                }
            }
        }
    }
    // The space the pane's scroll bar takes while it shows: R moves left by
    // it. Set a turn later, so the bar's coming and the content's width
    // never feed each other in one pass.
    property real barRoom: 0
    Timer {
        id: barTimer
        interval: 0
        // A style may keep the bar visible and only fade it: what counts is
        // whether the content is taller than the view.
        onTriggered: panel.barRoom = bodyBar.visible && bodyBar.policy !== ScrollBar.AlwaysOff
                                     && bodyBar.size < 1.0 ? bodyBar.width : 0
    }
    Flickable {
        id: bodyScroll
        objectName: "endpointBodyScroll"
        anchors.fill: parent
        clip: true
        interactive: contentHeight > height + 0.5
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: bodyColumn.height
        onContentHeightChanged: if (editor.grown) Qt.callLater(editor.showLine)
        ScrollBar.vertical: ScrollBar {
            id: bodyBar
            objectName: "endpointBodyScrollBar"
            policy: ScrollBar.AsNeeded
            onVisibleChanged: barTimer.restart()
            onSizeChanged: barTimer.restart()
            onWidthChanged: barTimer.restart()
        }
        // The blocks from the top at their own heights, the top and bottom
        // padding included; the room under the last block stays empty.
        Item {
            id: bodyColumn
            objectName: "endpointBodyColumn"
            width: bodyScroll.width - panel.barRoom
            height: blocks.implicitHeight + 2 * Type.groupSpacing
            ColumnLayout {
                id: blocks
                y: Type.groupSpacing
                width: parent.width
                spacing: 0
                // The host's own header and footer follow the selection, not the
                // connection: they are its chrome, shown while the panel shows its
                // kind, connected or not.
                Loader {
                    id: hostHeader
                    Layout.fillWidth: true
                    active: panel.selectionMatches && panel.headerComponent !== null
                    visible: active
                    sourceComponent: panel.headerComponent
                }
                // Nothing selected: one sentence where the title would be.
                Label {
                    objectName: "emptyEndpointLabel"
                    visible: (panel.showSelection && !panel.hasSelection)
                             || (!panel.showSelection && panel.retainedText.length === 0)
                    Layout.fillWidth: true
                    Layout.topMargin: hostHeader.visible ? Type.groupSpacing : 0
                    Layout.leftMargin: Type.padding
                    Layout.rightMargin: Type.padding
                    Layout.minimumHeight: Type.controlHeight
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: panel.showSelection ? panel.emptyText
                        : panel.categoryFilter === 1 ? qsTr("Select a Field")
                        : panel.categoryFilter === 2 ? qsTr("Select a Command") : qsTr("Select a Service")
                    color: Theme.textMuted
                }
                EndpointTitleRow {
                    id: titleRow
                    panel: panel
                    available: bodyColumn.width - 2 * Type.padding
                    strip: noticeStrip
                    wide: columns.wide
                    factsBeside: columns.beside
                    inputRefused: editor.refuses
                    // Over a structure not read, or values from before a change,
                    // a Read is what comes next; over the device's own, Apply.
                    draftOpen: {
                        void panel.valueModelRevision
                        return (panel.editing || editor.refuses) && !(panel.valuesModel && panel.valuesModel.shape === true)
                    }
                    // A backend may refuse, or keep the switch to itself.
                    onAllowed: {
                        try {
                            panel.details.allowMutations = true
                        } catch (error) {
                            console.warn("Changes could not be allowed: " + error)
                        }
                    }
                    // The table's current row takes the focus, the value edited
                    // after Cancel and Apply - never the next button, so a second
                    // Enter writes and executes nothing (DE-3). With no table the
                    // panel itself holds it.
                    onFocusFreed: shown => {
                        // Hidden or disabled whole, the panel has no place for it.
                        if (!panel.visible || !panel.enabled)
                            return
                        const view = panel.showMetadata && metadataLoader.item ? metadataLoader.item.table
                                   : valueSlot.visible && valueTree.rows > 0 ? valueTree
                                   : responseSlot.visible && responseTree.rows > 0 ? responseTree : null
                        if (view === null) {
                            panel.forceActiveFocus()
                            return
                        }
                        const values = panel.valuesModel
                        if (view === valueTree && editor.path.length > 0 && (panel.editing || view.currentIndexRow() < 0)
                            && typeof values.indexOfPath === "function") {
                            const index = values.indexOfPath(editor.path)
                            panel.setCurrentRow(view, index && index.valid ? view.rowAtIndex(index) : -1)
                        }
                        view.unshown = !shown
                        view.forceActiveFocus()
                    }
                    visible: panel.showSelection && panel.hasSelection
                    Layout.fillWidth: true
                    Layout.topMargin: hostHeader.visible ? Type.groupSpacing : 0
                    Layout.leftMargin: Type.padding
                    Layout.rightMargin: Type.padding
                }
                // The status line, under the title at every width.
                EndpointStatus {
                    id: statusRow
                    readonly property bool past: panel.retainedText.length > 0
                    visible: (panel.showSelection && panel.hasSelection) || past
                    Layout.fillWidth: true
                    Layout.topMargin: Type.tight
                    Layout.leftMargin: Type.padding
                    Layout.rightMargin: Type.padding
                    words: past ? panel.retainedText : panel.statusInfo.text
                    failed: !past && panel.statusInfo.failed === true
                    warning: !past && panel.statusInfo.warning === true
                    tip: typeof panel.statusInfo.tip === "string" ? panel.statusInfo.tip : ""
                    typedBefore: !past && panel.statusInfo.typedBefore === true && typeof panel.details.useTyped === "function"
                    typedWaits: !past && panel.statusInfo.typedWaits === true && typeof panel.details.dropTyped === "function"
                    onTypedTaken: panel.details.useTyped()
                    onTypedLeft: panel.details.dropTyped()
                }
                // What it is, under what happened (the news first), where the
                // table leaves no room beside it.
                EndpointInfoLines {
                    visible: panel.showSelection && panel.hasSelection && !columns.beside
                    Layout.fillWidth: true
                    Layout.topMargin: Type.tight
                    Layout.leftMargin: Type.padding
                    Layout.rightMargin: Type.padding
                    available: bodyColumn.width - 2 * Type.padding
                    info: panel.selectionLine
                    idNote: panel.idNote
                    help: panel.contextHelp
                    modbus: panel.modbusLine
                    modbusHelp: facts.modbusHelp
                    onModbusMenuRequested: modbusMenu.popup()
                }
                // Where the notice stands when the title row has no room for it.
                Item {
                    id: noticeStrip
                    visible: panel.refusalText.length > 0 && !titleRow.noticeInRow
                    Layout.fillWidth: true
                    Layout.preferredHeight: titleRow.noticeHeight
                    Layout.topMargin: Type.groupSpacing
                    Layout.leftMargin: Type.padding
                    Layout.rightMargin: Type.padding
                }
                // Section 1: a Field's value, a Command's arguments or a
                // Service's request - its heading row, its rows (or the quiet
                // line), its footnote.
                ColumnLayout {
                    id: valueSection
                    objectName: "valueSection"
                    visible: panel.showSelection && panel.hasSelection
                    Layout.fillWidth: true
                    Layout.rightMargin: columns.beside ? columns.factsRoom : 0
                    Layout.topMargin: Type.groupSpacing
                    spacing: 0
                    readonly property string sectionName: panel.selectedCategory === 1 ? ""
                        : panel.selectedCategory === 3 ? qsTr("Request") : qsTr("Arguments")
                    TableHeading {
                        id: valueHeading
                        objectName: "valueTableHeader"
                        Layout.fillWidth: true
                        title: valueSection.sectionName
                        bare: panel.noArguments
                        view: panel.showMetadata && metadataLoader.item ? metadataLoader.item.table : valueTree
                    }
                    QuietLine {
                        objectName: "noArgumentsLabel"
                        visible: panel.noArguments
                        text: panel.serviceSelected ? qsTr("No request values.") : qsTr("No arguments.")
                    }
                    Loader {
                        id: metadataLoader
                        objectName: "metadataTableSlot"
                        active: panel.showMetadata && panel.metadataFresh; visible: active
                        Layout.fillWidth: true
                        Layout.preferredHeight: item ? item.table.contentHeight : 0
                        sourceComponent: Component {
                          Item {
                            readonly property alias table: metadataTree
                            DetailTree {
                                id: metadataTree
                                objectName: "metadataTree"
                                windowTop: blocks.y + valueSection.y + metadataLoader.y
                                section: ""
                                headed: true
                                Keys.onPressed: function(event) { event.accepted = panel.treeKey(metadataTree, event) }
                                // One root per table (spec A): the Field's own row, open,
                                // its members under it and folded below that. The table's
                                // root is the Field's parent, so the Field is row 0. Set on
                                // the next turn: showing the rows loads them, which must not
                                // happen inside a host's selection.
                                readonly property var definitionRoot: panel.details ? panel.details.definitionRootIndex : undefined
                                function showDefinition() {
                                    rootIndex = definitionRoot
                                    fieldRoot.restart()
                                }
                                onDefinitionRootChanged: showDefinition()
                                // Two Fields of one group share their root.
                                Connections { target: panel; function onSelectedPathChanged() { metadataTree.showDefinition() } }
                                // A filter change keeps the table's expanded set while the rows
                                // under it are made again, and the members show twice: the
                                // Field's row is opened again after every change.
                                Connections {
                                    target: metadataTree.model
                                    ignoreUnknownSignals: true
                                    function onRowsInserted() { fieldRoot.restart() }
                                    function onRowsRemoved() { fieldRoot.restart() }
                                    function onLayoutChanged() { fieldRoot.restart() }
                                    function onModelReset() { fieldRoot.restart() }
                                }
                                Component.onCompleted: fieldRoot.restart()
                                // Taken away by its Loader, the table loses its context at
                                // once but is deleted later, and a row still being made
                                // finishes into a layout of its own: on a stopped Batch run
                                // a rebuild queued just before the table went then asked
                                // the dead context for row 0 ("TableView: failed loading
                                // index: 0", BA-6). Without a delegate that rebuild leaves
                                // the table empty. The model stays: taking it away under a
                                // row being made warns of its own.
                                Component.onDestruction: delegate = null
                                Timer {
                                    id: fieldRoot
                                    interval: 0
                                    onTriggered: panel.openDefinitionRoot(metadataTree)
                                }
                                model: panel.definitionsModel; rootIndex: definitionRoot
                                activeFocusOnTab: true
                                selectionModel: ItemSelectionModel { model: metadataTree.model }
                                // Tab leaves the view and the arrows move within it, as in any
                                // grid; TableView itself would step through every cell first (S4-E).
                                Keys.onTabPressed: metadataTree.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                                Keys.onBacktabPressed: metadataTree.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                                delegate: DetailRow {
                                    id: metadataDelegate
                                    objectName: "endpointRow"
                                    required property string name
                                    required property string detail
                                    required property bool isEndpoint
                                    readonly property bool twoLines: false
                                    readonly property string typeText: typeof model.typeText === "string" ? model.typeText : ""
                                    cellName: name; cellType: typeText; cellValue: qsTr("Not read")
                                    cellHint: detail + "\n" + panel.contextHelp
                                    container: depth === 0
                                    kind: typeof model.kind === "string" && model.kind.length > 0 ? model.kind
                                        : /\]$/.test(typeText) ? "array" : /^struct/.test(typeText) ? "struct" : "value"
                                    // Not read: "–" where each value will be, at its
                                    // alignment; an open branch shows nothing there.
                                    valueComponent: Label {
                                        objectName: "metadataValueLabel"
                                        height: Type.rowHeight
                                        verticalAlignment: Text.AlignVCenter
                                        text: metadataDelegate.hasChildren && metadataDelegate.expanded ? "" : "–"
                                        font.family: Type.fixedFamily
                                        color: metadataDelegate.highlighted ? Theme.selectedForeground : Theme.textMuted
                                        horizontalAlignment: metadataDelegate.hasChildren
                                            || form.compact
                                            || /^(?:[usi](?:8|16|32|64)|f(?:32|64)|bool)$/.test(metadataDelegate.typeText)
                                            ? Text.AlignRight : Text.AlignLeft
                                        Accessible.description: qsTr("Not read")
                                    }
                                }
                            }
                          }
                        }
                    }
                    Item {
                      id: valueSlot
                      objectName: "valueTableSlot"
                      visible: !panel.showMetadata && !panel.noArguments
                      Layout.fillWidth: true
                      Layout.preferredHeight: valueTree.contentHeight
                      DetailTree {
                        id: valueTree
                        objectName: "valueTree"
                        windowTop: blocks.y + valueSection.y + valueSlot.y
                        section: panel.headed ? "request" : "value"
                        headed: panel.headed
                        model: panel.valuesModel
                        rootIndex: {
                            void panel.valueModelRevision
                            void panel.valueRowsRevision
                            return valueTree.takenRoot(panel.valuesModel, panel.headed)
                        }
                        activeFocusOnTab: true
                        editTriggers: TableView.NoEditTriggers
                        Keys.onPressed: function(event) {
                            if (panel.treeKey(valueTree, event))
                                event.accepted = true
                            else
                                panel.openCurrent(valueTree, event)
                        }
                        selectionModel: ItemSelectionModel { model: valueTree.model }
                        // Tab leaves the view and the arrows move within it, as in any
                        // grid; TableView itself would step through every cell first (S4-E).
                        Keys.onTabPressed: valueTree.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                        Keys.onBacktabPressed: valueTree.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                        delegate: DetailRow {
                            id: valueDelegate
                            objectName: "valueRow"
                            toolTipName: "valueToolTip"
                            required property string name
                            required property string detail
                            required property string value
                            required property bool isAggregate
                            required property int childCount
                            required property int loadedCount
                            required property bool editable
                            readonly property var summaryParts: model.summaryParts !== undefined ? model.summaryParts : []
                            // As many digits after the point as the device says, for the eye; "" and [] where nothing is rounded.
                            readonly property string rounded: typeof model.rounded === "string" ? model.rounded : ""
                            readonly property var summaryRounded: model.summaryRounded !== undefined ? model.summaryRounded : []
                            readonly property string summaryKind: typeof model.summaryKind === "string" ? model.summaryKind : ""
                            readonly property int itemCount: typeof model.itemCount === "number" ? model.itemCount : -1
                            readonly property string rowPath: typeof model.path === "string" ? model.path : ""
                            readonly property int unsentRows: typeof model.unsentCount === "number" ? model.unsentCount : (model.unsent === true ? 1 : 0)
                            readonly property string typeText: typeof model.typeText === "string" ? model.typeText : ""
                            readonly property string deviceText: typeof model.deviceText === "string" ? model.deviceText : ""
                            readonly property string canonicalText: typeof model.canonicalText === "string" ? model.canonicalText : ""
                            readonly property string editorKind: typeof model.editorKind === "string" ? model.editorKind : "text"
                            readonly property var editorChoices: model.editorChoices !== undefined ? model.editorChoices : []
                            readonly property bool choicesTruncated: model.editorChoicesTruncated === true
                            readonly property string takes: typeof model.takes === "string" ? model.takes : ""
                            readonly property string unit: typeof model.unit === "string" ? model.unit : ""
                            readonly property string limitsHint: typeof model.limitsHint === "string" ? model.limitsHint : ""
                            readonly property int beyond: typeof model.beyond === "number" ? model.beyond : 0
                            readonly property string beyondWords: typeof model.beyondWords === "string" ? model.beyondWords : ""
                            readonly property string defaultWords: typeof model.defaultWords === "string" ? model.defaultWords : ""
                            readonly property string defaultText: typeof model.defaultText === "string" ? model.defaultText : ""
                            readonly property bool stale: model.stale === true
                            readonly property string staleNote: typeof model.staleNote === "string" ? model.staleNote : ""
                            readonly property bool updated: model.updated === true
                            // The Field's own row, which its type alone, before a read
                            // or after a change, names with nothing.
                            readonly property bool fieldRow: !panel.headed && depth === 0
                            readonly property bool rootRow: isAggregate && fieldRow
                            // A grid row's name is its first index (DT-1).
                            readonly property bool gridRow: model.grid === true
                            gridCells: gridRow && model.gridCells !== undefined ? model.gridCells : []
                            gridParent: model.gridParent === true
                            gridItems: itemCount
                            cellStale: stale
                            cellsLocked: panel.changesOff || panel.working || aside
                            cellSetText: function(index, text, back) {
                                const values = panel.valuesModel
                                return !!values && owed.give(values.index(index, 0, valueTree.index(valueDelegate.row, 0)),
                                                             gridCells[index].path, gridCells[index].editorText, text, back)
                            }
                            cellLimitsCheck: function(index, text) {
                                const values = panel.valuesModel
                                return values && typeof values.limitsRefusal === "function"
                                    ? values.limitsRefusal(values.index(index, 0, valueTree.index(valueDelegate.row, 0)), text) : ""
                            }
                            cellStepText: function(index, text, direction) {
                                const values = panel.valuesModel
                                return values && typeof values.limitsStepped === "function"
                                    ? values.limitsStepped(values.index(index, 0, valueTree.index(valueDelegate.row, 0)), text, direction) : ""
                            }
                            // "Not applied · device holds 3" under a value kept
                            // after a refused Apply (WL-9 C4).
                            readonly property string note: typeof model.note === "string" ? model.note : ""
                            kind: typeof model.kind === "string" && model.kind.length > 0 ? model.kind
                                : !isAggregate ? "value" : summaryKind === "struct" ? "struct" : "array"
                            cellName: rootRow || (fieldRow && name.length === 0) ? panel.lastSegment(panel.selection, name)
                                : gridRow && name.indexOf("\u2026") > 0 ? name.substring(0, name.indexOf("\u2026")) + "]" : name
                            // The elements' type is said once, on the array's row.
                            cellType: gridRow ? "" : typeText; cellHint: detail; cellValue: rounded.length > 0 ? rounded : value
                            editorText: typeof model.editorText === "string" ? model.editorText : ""
                            rangeText: typeof model.rangeText === "string" ? model.rangeText : ""
                            cellPath: rowPath
                            pathPrefix: panel.headed ? panel.selection + (panel.serviceSelected ? qsTr(" request: ") : qsTr(" arguments: "))
                                                      : panel.selection
                            container: rootRow
                            unsent: model.unsent === true
                            unsentCount: unsentRows
                            unsentWords: unsentRows <= 0 ? ""
                                : panel.headed ? (unsentRows === 1 ? qsTr("1 value not yet sent") : qsTr("%L1 values not yet sent").arg(unsentRows))
                                : (unsentRows === 1 ? qsTr("1 value edited, not applied") : qsTr("%L1 values edited, not applied").arg(unsentRows))
                            TableView.onReused: {
                                if (gridItem)
                                    gridItem.reset()
                                if (valueItem && typeof valueItem.reset === "function") {
                                    valueItem.reset()
                                    valueItem.maybeFlash()
                                }
                            }
                            valueComponent: DetailValue {
                                objectName: "valueCell"
                                editorRoom: valueDelegate.valueRoom
                                path: valueDelegate.rowPath
                                name: valueDelegate.fieldRow ? valueDelegate.cellName : valueDelegate.name
                                value: valueDelegate.value
                                rounded: valueDelegate.rounded
                                typeText: valueDelegate.typeText
                                detail: valueDelegate.detail
                                isAggregate: valueDelegate.isAggregate
                                childCount: valueDelegate.childCount
                                loadedCount: valueDelegate.loadedCount
                                expanded: valueDelegate.expanded
                                summaryParts: valueDelegate.summaryParts
                                summaryRounded: valueDelegate.summaryRounded
                                summaryKind: valueDelegate.summaryKind
                                itemCount: valueDelegate.itemCount
                                restRoom: valueDelegate.restRoom
                                captionRoom: valueDelegate.captionRoom
                                captionRightRoom: valueDelegate.captionRightRoom
                                editable: valueDelegate.editable
                                editorText: valueDelegate.editorText
                                deviceText: valueDelegate.deviceText
                                editorKind: valueDelegate.editorKind
                                editorChoices: valueDelegate.editorChoices
                                defaultText: valueDelegate.defaultText
                                choicesTruncated: valueDelegate.choicesTruncated
                                canonicalText: valueDelegate.canonicalText
                                takes: valueDelegate.takes
                                unit: valueDelegate.unit
                                limitsHint: valueDelegate.limitsHint
                                beyond: valueDelegate.beyond
                                beyondWords: valueDelegate.beyondWords
                                stale: valueDelegate.stale
                                staleNote: valueDelegate.staleNote
                                standingNote: valueDelegate.note.length > 0 ? valueDelegate.note : unsaid.wordsFor(path)
                                highlighted: valueDelegate.highlighted
                                updated: valueDelegate.updated
                                updatedAt: panel.valuesResetAt
                                reducedMotion: panel.reducedMotion
                                // Changes off: the value shows, nothing takes input,
                                // and the strip above says why. A row put aside is
                                // nobody's until it is used again.
                                locked: panel.changesOff || panel.working || valueDelegate.aside
                                // While the owner is busy the frames stay, though
                                // no cell takes text then: a request's, and a
                                // writable Field's values as they stand.
                                framed: !panel.changesOff && !panel.disconnected && !isAggregate
                                        && (editable || (panel.providerBusy && (valueTree.headed
                                            || (panel.selectionInfo.writable === true && !noValue && !stale))))
                                setText: function(text, back) {
                                    return owed.give(valueTree.modelIndex(Qt.point(0, valueDelegate.row)), path, editorText, text, back === true)
                                }
                                limitsCheck: function(text) {
                                    const values = panel.valuesModel
                                    return values && typeof values.limitsRefusal === "function"
                                        ? values.limitsRefusal(valueTree.modelIndex(Qt.point(0, valueDelegate.row)), text) : ""
                                }
                                stepText: function(text, direction) {
                                    const values = panel.valuesModel
                                    return values && typeof values.limitsStepped === "function"
                                        ? values.limitsStepped(valueTree.modelIndex(Qt.point(0, valueDelegate.row)), text, direction) : ""
                                }
                                loadMore: function() {
                                    panel.valuesModel.fetchMore(valueTree.modelIndex(Qt.point(0, valueDelegate.row)))
                                }
                                onTabbed: function(forward) { panel.openNext(valueTree, valueDelegate.row, forward) }
                                onFinished: function(byKey) {
                                    // A provider whose values are steps (the Batch's item)
                                    // starts the next change of this value as a new one.
                                    if (panel.details)
                                        panel.details.closeValue()
                                    if (byKey)
                                        valueTree.forceActiveFocus()
                                }
                            }
                        }
                      }
                    }
                    // Under the table, never between heading and rows: where a
                    // request's values start, where a write's start, or which
                    // read the values on show are from.
                    Footnote {
                        id: valueNote
                        objectName: "valueSectionCaption"
                        readonly property bool stale: !!panel.valuesModel && panel.valuesModel.stale === true
                                                      && typeof panel.valuesModel.staleNote === "string"
                                                      && panel.valuesModel.staleNote.length > 0
                        visible: !panel.noArguments && text.length > 0
                        text: stale ? panel.valuesModel.staleNote
                            : panel.selectedCategory !== 1 ? ""
                            : panel.details ? panel.details.valueNote : ""
                    }
                    // The device's defaults (DF-1): under the table, and in its
                    // order of Tab. Where the table's end is out of sight the line
                    // waits at the pane's lower edge, over the rows, unless the pane
                    // is too low for both.
                    Item {
                        id: defaultsSlot
                        visible: defaultsBar.offered
                        Layout.fillWidth: true
                        Layout.preferredHeight: defaultsBar.roomNeeded
                        DefaultsBar {
                            id: defaultsBar
                            panel: panel
                            roleAt: (values, index, role) => owed.roleAt(values, index, role)
                            readonly property real restY: blocks.y + valueSection.y + defaultsSlot.y
                            readonly property real edgeY: bodyScroll.contentY + bodyScroll.height - height
                            readonly property bool mayWait: panel.height >= Type.bodyPixels * 16
                            waiting: mayWait && restY > edgeY + 0.5
                                     && edgeY >= blocks.y + valueSection.y + valueSlot.y + 2 * Type.rowHeight
                            y: waiting ? edgeY - restY : 0
                            width: parent.width
                            height: implicitHeight
                            onFocusFreed: shown => titleRow.focusFreed(shown)
                            onLeaving: {
                                if (!editor.open)
                                    return
                                const held = editor.cell.typing === true
                                editor.cell.keep(false, true)
                                if (held)
                                    titleRow.focusFreed(false)
                            }
                            onGiven: paths => unsaid.drop(paths)
                            // Reached by the keys, it is brought into sight.
                            onHoldsFocusChanged: {
                                if (!holdsFocus || waiting)
                                    return
                                if (restY > edgeY)
                                    bodyScroll.contentY = Math.max(0, Math.min(restY + height, bodyScroll.contentHeight) - bodyScroll.height)
                                else if (restY < bodyScroll.contentY)
                                    bodyScroll.contentY = restY
                            }
                        }
                    }
                }
                // Section 2: a Service's response, under its request at every
                // width; its structure before a call, "–" in every value.
                ColumnLayout {
                    id: responseSection
                    objectName: "responseSection"
                    visible: panel.showResponse
                    Layout.fillWidth: true
                    Layout.rightMargin: columns.beside ? columns.factsRoom : 0
                    Layout.topMargin: Type.sectionSpacing
                    spacing: 0
                    readonly property bool hasRows: {
                        void panel.responseModelRevision
                        void panel.responseRowsRevision
                        return panel.responseMatches && !!panel.responsesModel && typeof panel.responsesModel.rowCount === "function"
                            && panel.responsesModel.rowCount() > 0
                    }
                    // A response from before the request changed, or from before
                    // a call that failed: muted, with a note under it.
                    readonly property bool stale: !!panel.responsesModel && panel.responsesModel.stale === true
                    TableHeading {
                        id: responseTableHeader
                        objectName: "responseTableHeader"
                        Layout.fillWidth: true
                        title: qsTr("Response")
                        bare: panel.noResponseValues
                        view: responseTree
                        Accessible.description: panel.details ? panel.details.serviceResponseEndpoint : ""
                    }
                    QuietLine {
                        objectName: "noResponseLabel"
                        visible: panel.noResponseValues
                        text: qsTr("No response values.")
                    }
                    Item {
                      id: responseSlot
                      objectName: "responseTableSlot"
                      visible: responseSection.hasRows && !panel.noResponseValues
                      Layout.fillWidth: true
                      Layout.preferredHeight: responseTree.contentHeight
                      DetailTree {
                        id: responseTree
                        objectName: "responseTree"
                        windowTop: blocks.y + responseSection.y + responseSlot.y
                        section: "response"
                        headed: true
                        model: panel.responsesModel
                        rootIndex: {
                            void panel.responseModelRevision
                            return responseTree.takenRoot(panel.responsesModel, true)
                        }
                        activeFocusOnTab: true
                        Keys.onPressed: function(event) { event.accepted = panel.treeKey(responseTree, event) }
                        selectionModel: ItemSelectionModel { model: responseTree.model }
                        // Tab leaves the view and the arrows move within it, as in any
                        // grid; TableView itself would step through every cell first (S4-E).
                        Keys.onTabPressed: responseTree.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                        Keys.onBacktabPressed: responseTree.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                        delegate: DetailRow {
                            id: responseDelegate
                            objectName: "responseRow"
                            toolTipName: "responseToolTip"
                            required property string name
                            required property string detail
                            required property string value
                            required property bool isAggregate
                            required property int childCount
                            required property int loadedCount
                            readonly property var summaryParts: model.summaryParts !== undefined ? model.summaryParts : []
                            // As many digits after the point as the device says, for the eye; "" and [] where nothing is rounded.
                            readonly property string rounded: typeof model.rounded === "string" ? model.rounded : ""
                            readonly property var summaryRounded: model.summaryRounded !== undefined ? model.summaryRounded : []
                            readonly property string summaryKind: typeof model.summaryKind === "string" ? model.summaryKind : ""
                            readonly property int itemCount: typeof model.itemCount === "number" ? model.itemCount : -1
                            readonly property string typeText: typeof model.typeText === "string" ? model.typeText : ""
                            // The unit and the range the reply's type declares (VL-3).
                            readonly property string unit: typeof model.unit === "string" ? model.unit : ""
                            readonly property string limitsHint: typeof model.limitsHint === "string" ? model.limitsHint : ""
                            readonly property int beyond: typeof model.beyond === "number" ? model.beyond : 0
                            readonly property string beyondWords: typeof model.beyondWords === "string" ? model.beyondWords : ""
                            readonly property bool stale: model.stale === true
                            readonly property string staleNote: typeof model.staleNote === "string" ? model.staleNote : ""
                            readonly property bool updated: model.updated === true
                            readonly property bool gridRow: model.grid === true
                            gridCells: gridRow && model.gridCells !== undefined ? model.gridCells : []
                            gridParent: model.gridParent === true
                            gridItems: itemCount
                            cellStale: stale
                            cellsLocked: true
                            cellName: gridRow && name.indexOf("\u2026") > 0 ? name.substring(0, name.indexOf("\u2026")) + "]" : name
                            cellType: gridRow ? "" : typeText; cellHint: stale && staleNote.length > 0 ? staleNote : detail
                            cellValue: rounded.length > 0 ? rounded : value
                            cellPath: typeof model.path === "string" ? model.path : ""
                            pathPrefix: panel.selection + qsTr(" response: ")
                            editorText: typeof model.editorText === "string" ? model.editorText : ""
                            rangeText: typeof model.rangeText === "string" ? model.rangeText : ""
                            container: false
                            kind: typeof model.kind === "string" && model.kind.length > 0 ? model.kind
                                : !isAggregate ? "value" : summaryKind === "struct" ? "struct" : "array"
                            TableView.onReused: if (valueItem && typeof valueItem.maybeFlash === "function") valueItem.maybeFlash()
                            valueComponent: DetailValue {
                                objectName: "responseCell"
                                name: responseDelegate.name
                                value: responseDelegate.value
                                rounded: responseDelegate.rounded
                                typeText: responseDelegate.typeText
                                detail: responseDelegate.detail
                                isAggregate: responseDelegate.isAggregate
                                childCount: responseDelegate.childCount
                                loadedCount: responseDelegate.loadedCount
                                expanded: responseDelegate.expanded
                                summaryParts: responseDelegate.summaryParts
                                summaryRounded: responseDelegate.summaryRounded
                                summaryKind: responseDelegate.summaryKind
                                itemCount: responseDelegate.itemCount
                                restRoom: responseDelegate.restRoom
                                captionRoom: responseDelegate.captionRoom
                                captionRightRoom: responseDelegate.captionRightRoom
                                unit: responseDelegate.unit
                                limitsHint: responseDelegate.limitsHint
                                beyond: responseDelegate.beyond
                                beyondWords: responseDelegate.beyondWords
                                stale: responseDelegate.stale
                                staleNote: responseDelegate.staleNote
                                highlighted: responseDelegate.highlighted
                                updated: responseDelegate.updated
                                updatedAt: panel.responsesResetAt
                                reducedMotion: panel.reducedMotion
                                loadMore: function() {
                                    panel.responsesModel.fetchMore(responseTree.modelIndex(Qt.point(0, responseDelegate.row)))
                                }
                            }
                        }
                      }
                    }
                    Footnote {
                        objectName: "responseStaleNote"
                        visible: responseSection.hasRows && responseSection.stale && text.length > 0
                        text: !!panel.responsesModel && typeof panel.responsesModel.staleNote === "string"
                              ? panel.responsesModel.staleNote : ""
                    }
                }
                // The room the facts need past a short table.
                Item {
                    id: factsTail
                    visible: factsColumn.visible
                    Layout.preferredHeight: Math.max(0, factsColumn.height - factsColumn.tables)
                }
                Loader {
                    Layout.fillWidth: true
                    Layout.topMargin: active ? Type.sectionSpacing : 0
                    active: panel.selectionMatches && panel.footerComponent !== null
                    visible: active
                    sourceComponent: panel.footerComponent
                }
            }
            // The facts beside the tables (DE-3), behind a line at the tables'
            // right edge as long as the taller of the two.
            Rectangle {
                objectName: "endpointFactsLine"
                visible: factsColumn.visible
                x: columns.tableWidth
                y: factsColumn.y
                width: 1
                height: Math.max(factsColumn.height, factsColumn.tables)
                color: Theme.outlineVariant
            }
            EndpointFacts {
                id: factsColumn
                visible: columns.beside && panel.showSelection && panel.hasSelection
                // How far down the tables reach from the first heading.
                readonly property real tables: (responseSection.visible ? responseSection.y + responseSection.height
                                                                        : valueSection.y + valueSection.height) - valueSection.y
                x: columns.tableWidth + columns.factsGap
                y: blocks.y + valueSection.y
                width: columns.factsWidth
                height: implicitHeight
                list: facts.list
                onMenuRequested: modbusMenu.popup()
            }
            Menu {
                id: modbusMenu
                objectName: "endpointModbusMenu"
                MenuItem {
                    objectName: "endpointModbusCopy"
                    text: qsTr("Copy Modbus Line")
                    onTriggered: Clipboard.setText(panel.modbusLine)
                }
            }
        }
    }
    // Work under way: one line over the top padding, never a spinner, and no
    // height of its own.
    ProgressLine {
        objectName: "endpointProgress"
        x: 0
        y: 0
        z: 2
        width: panel.width
        visible: panel.progressShown
        running: panel.progressShown && panel.working
        reducedMotion: panel.reducedMotion
        description: panel.statusInfo.text
    }
    Timer { id: valueRevision; interval: 0; onTriggered: ++panel.valueRowsRevision }
    Timer { id: responseRevision; interval: 0; onTriggered: ++panel.responseRowsRevision }
    Connections {
        target: panel.valuesModel
        ignoreUnknownSignals: true
        function onModelReset() {
            ++panel.valueModelRevision
            panel.valuesResetAt = Date.now()
            rootFetch.restart()
            Qt.callLater(function() { if (valueTree) valueTree.forceLayout() })
        }
        // The same Field read again: its rows stay and take the new values
        // in place (ValueModel::refreshSnapshot); the changed cells flash
        // from now, as after a reset.
        function onRefreshing() { panel.valuesResetAt = Date.now() }
        // After the change settles: a view that fetches rows while it takes its
        // root index would otherwise re-evaluate that very binding.
        function onRowsInserted() { valueRevision.restart() }
        function onRowsRemoved() { valueRevision.restart() }
    }
    Connections {
        target: panel.responsesModel
        function onModelReset() {
            ++panel.responseModelRevision
            panel.responsesResetAt = Date.now()
            rootFetch.restart()
            Qt.callLater(function() { if (responseTree) responseTree.forceLayout() })
        }
        function onRowsInserted() { responseRevision.restart() }
        function onRowsRemoved() { responseRevision.restart() }
    }
    Connections {
        target: panel.details
        function onReadFinished(published) {
            ++panel.valueModelRevision
            if (published) {
                panel.settleTables()
                Qt.callLater(function() { if (valueTree) valueTree.forceLayout() })
            }
        }
        function onOvertaken() { if (editor.open) panel.details.stayOpen(editor.cell.path, editor.cell.typedText()) }
        function onClosing() { editor.close() }
    }
}
