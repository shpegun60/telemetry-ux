// What the JSON, Descriptor and Values viewers share: a decoded file's tree
// under its Find row. Find waits a moment after typing (a file of megabytes
// takes a fifth of a second to look through), counts the matches and says in
// words when it stopped at a bound; the tree then opens to the matches, their
// parents open and the matches folded, and cleared it folds again with the
// current row in view. The keys every tree shares come from TreeKeys.js; what
// differs between the viewers is theirs - the host gives the model, the
// delegate, the column titles (the default content, shown between Find and the
// tree), its menu and what its own Ctrl+C and Ctrl+Shift+C copy. An index is
// taken from the selection when it is used, never kept: Find changes the
// shown rows under it. MIT.
//
// `decoded` is a JsonContent, a DescriptorContent or a ValuesContent; `prefix`
// ("json", "descriptor", "values") names the parts the checks look for:
// <prefix>Find, <prefix>Matches, <prefix>CopyNote and <prefix>Tree.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "TreeKeys.js" as TreeKeys

FocusScope {
    id: view

    required property var decoded
    required property string prefix
    // The tree as the content shows it, and what draws a row of it.
    property alias model: grid.model
    property alias delegate: grid.delegate
    // The branch guide the delegate draws, and the tree itself.
    property alias guide: branchGuide
    property alias tree: grid
    // The words of the Find field, as the host's language says them.
    property string findPlaceholder
    property string findName
    // The host's RowMenu, opened by openMenu(); with `valued` it is told
    // whether the current row has a value of its own (its `hasValue`).
    property var menu: null
    property bool valued: false
    // Whether the host's copies can stop at a bound: its note is shown.
    property bool copyNoted: false
    // Set while the host is being unloaded: nothing is started or focused.
    property bool retiring: false
    property alias findText: findField.text
    // Said after a copy that stopped at its bound; the next copy clears it.
    property string copyNote: ""
    // For enabling the menu only; actions read current() when they run.
    readonly property bool hasCurrent: grid.currentRow >= 0
    // Ctrl+C, and Ctrl+Shift+C: the host's own copies.
    signal copyRequested()
    signal subtreeCopyRequested()
    // A key neither the tree's shared keys nor these took: the host may
    // accept the event.
    signal keyUnhandled(var event)
    // The headings, between Find and the tree.
    default property alias headings: headingSlot.data

    function focusContent() { if (!retiring) grid.forceActiveFocus() }
    function openFind() {
        findField.forceActiveFocus()
        findField.selectAll()
    }
    function current() { return grid.selectionModel.currentIndex }
    // Stops what Find has waiting, for a host that is being unloaded.
    function retire() {
        retiring = true
        if (findLater)
            findLater.stop()
        if (showLater)
            showLater.stop()
    }
    // Find what the field holds now: the matches counted, the tree shown to them.
    function applyFind() {
        if (retiring)
            return
        findLater.stop()
        const text = findField.text
        const found = view.decoded.setFilter(text)
        const limited = text.length > 0 && view.decoded.findLimited()
        matches.limited = limited
        matches.text = text.length === 0 ? ""
                     : limited ? (found === 0 ? qsTr("No match within Find's bounds · narrow the search")
                                              : qsTr("%L1+ matches · narrow the search").arg(found))
                     : found === 1 ? qsTr("1 match") : qsTr("%L1 matches").arg(found)
        showLater.restart()
    }
    // After Find: the matches' parents open, the matches folded. Cleared:
    // folded again, as it opened, with the current row in view.
    function showFound() {
        if (retiring || !grid)
            return
        if (view.findText.length === 0) {
            grid.collapseRecursively()
            const index = view.current()
            if (index.valid) {
                grid.expandToIndex(index)
                grid.positionViewAtIndex(index, TableView.Contain)
            }
            return
        }
        // A shown row that is not a match leads to one; below a match, leave it folded.
        let matchDepth = -1
        for (let row = 0; row < grid.rows; ++row) {
            const depth = grid.depth(row)
            if (matchDepth >= 0 && depth > matchDepth)
                continue
            matchDepth = -1
            if (view.decoded.matches(grid.index(row, 0)))
                matchDepth = depth
            else if (!grid.isExpanded(row)) {
                grid.expand(row)
                // rows counts what is laid out: the rows this opened are
                // not in it until a layout, and the loop must reach them.
                grid.forceLayout()
            }
        }
    }
    // Copies the current node (or everything shown) in a format: "text", "json", "tsv".
    function copyAs(format, whole) {
        const text = whole ? view.decoded.textOfAll(format) : view.decoded.textOf(view.current(), format)
        if (text.length > 0)
            Clipboard.setText(text)
        view.copyNote = view.decoded.copyNote()
    }
    // A range has no path of its own: nothing is copied, the clipboard kept.
    function copyPath() {
        const path = view.decoded.pathOf(view.current())
        if (path.length > 0)
            Clipboard.setText(path)
    }
    function openMenu(index, from, x, y) {
        if (index && index.valid)
            grid.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
        if (view.valued)
            view.menu.hasValue = view.decoded.valueOf(view.current()).length > 0
        view.menu.openAt(from, x, y, TreeKeys.ofTreeView(grid), grid.currentRow)
    }

    Timer {
        id: findLater
        interval: 200
        onTriggered: view.applyFind()
    }
    // The tree shown to the matches once the rows have settled. A timer of the
    // view's own, not Qt.callLater: closing the tab takes it along.
    Timer {
        id: showLater
        interval: 0
        onTriggered: view.showFound()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Type.tight

        // Find: the matches and their parents, the rest folded away.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.padding
            TextField {
                id: findField
                objectName: view.prefix + "Find"
                Layout.fillWidth: true
                // A narrow view squeezes the field, never the tree below it.
                Layout.minimumWidth: 0
                Layout.maximumWidth: 320
                placeholderText: view.findPlaceholder
                Accessible.name: view.findName
                // Typing waits a moment before finding: in a file of megabytes
                // one find takes a fifth of a second. Cleared or Enter: at once.
                onTextChanged: {
                    if (text.length === 0)
                        view.applyFind()
                    else
                        findLater.restart()
                }
                onAccepted: view.applyFind()
                Keys.onEscapePressed: { text = ""; grid.forceActiveFocus() }
            }
            Label {
                id: matches
                objectName: view.prefix + "Matches"
                // Find stopped at a bound: the bound in words on hover.
                property bool limited: false
                color: Theme.textSecondary
                font.pointSize: Type.caption
                HoverHandler { id: matchesHover }
                ToolTip.visible: matches.limited && matchesHover.hovered
                ToolTip.text: view.decoded.findLimitText()
            }
            Label {
                objectName: view.prefix + "CopyNote"
                visible: view.copyNoted
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                color: Theme.warning
                font.pointSize: Type.caption
                text: view.copyNote
                Accessible.role: Accessible.AlertMessage
            }
        }

        // The columns' titles, at the rows' widths.
        ColumnLayout {
            id: headingSlot
            z: 1 // the resize guide lies over the rows
            Layout.fillWidth: true
            spacing: 0
        }

        HouseTree {
            id: grid
            BranchGuide { id: branchGuide; view: grid }
            objectName: view.prefix + "Tree"
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            Keys.onPressed: function(event) {
                const control = event.modifiers & Qt.ControlModifier
                const shift = event.modifiers & Qt.ShiftModifier
                // The keys every tree shares (TreeKeys.js), as in the Device
                // tree: Home and End; Right opens, then steps in, Left folds,
                // then steps out; "*" and "-" open and fold everything under
                // the row; Enter folds a branch; Alt+Shift+C copies the path;
                // the Menu key or Shift+F10 opens the row's menu. Ctrl+C is
                // the host's own copy.
                if (TreeKeys.handle(event, TreeKeys.ofTreeView(grid, {
                    openMenu: r => {
                        const item = grid.itemAtCell(Qt.point(0, r))
                        view.openMenu(view.current(), item ? item : grid, 16, item ? item.height : 16)
                        return true
                    },
                    copy: () => { view.copyRequested(); return true },
                    copyPath: () => { view.copyPath(); return true }
                }))) {
                    event.accepted = true
                    return
                }
                if (control && shift && event.key === Qt.Key_C) {
                    view.subtreeCopyRequested()
                } else if (control && event.key === Qt.Key_F) {
                    findField.forceActiveFocus()
                } else {
                    view.keyUnhandled(event)
                    return
                }
                event.accepted = true
            }
        }
    }
}
