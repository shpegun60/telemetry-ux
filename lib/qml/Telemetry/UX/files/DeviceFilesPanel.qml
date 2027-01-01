// The device's files as a tree of their own paths, with downloads and their
// progress. Reusable presentation: the host owns the models, the dialogs and
// every write to disk. MIT.
//
// The host gives `files` (DeviceFilesModel) and `transfers`
// (DeviceFileTransfers). Download asks the host for a destination through
// downloadRequested(selection) - a save dialog for one file, a folder for
// several - and the host calls transfers.download(...). Open asks the host to
// show a file through openRequested(file) - a double-click, Enter, or the
// menu's first item - and Open with through openWithRequested(file, view),
// view being "table", "text", "hex" or "external"; Show in folder through
// showInFolderRequested(localPath).
//
// As in a file explorer, the actions are in a context menu (right click, the
// Menu key, Shift+F10) rather than buttons, and they act on the selection,
// which the model keeps. Click, Ctrl+click and Shift+click select; the arrows,
// Home, End, Page Up and Page Down move it (Shift extends, Ctrl moves alone);
// Space adds or removes the current row; Enter opens the selection, or folds
// a folder; Ctrl+S downloads, Alt+Shift+C copies the path, Alt+Enter shows the
// properties, Ctrl+A selects every readable file, Esc and Ctrl+Shift+A select
// none, Ctrl+R refreshes. The host calls registerQmlTypes() first (Clipboard).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

ThemedPane {
    id: panel
    objectName: "deviceFilesPane"
    padding: 0

    required property var files
    required property var transfers
    property bool reducedMotion: Motion.reduced
    // A host Explorer can provide its own compact section header and actions.
    property bool headerShown: true
    // Transfers under the list; a host that gives them a dock of their own
    // (DeviceTransfersPanel) sets this false.
    property bool transfersShown: true
    // For a program of one's own: the folder of the connection's own files begins folded and is left out of
    // Select all and Download all, how many are selected in a folder is said where it is folded, and the letters
    // of access are away until the user shows them. May still change.
    property bool quiet: false
    // The letters of access are a column of the list, until the user hides it: a quiet one has them for a program that writes files.
    // May still change.
    property bool accessOffered: !quiet
    // Whether the host opens files. Without it a double click and Enter download, and the menu has no Open.
    // May still change.
    property bool openable: true

    signal downloadRequested(var selection)
    signal openRequested(var file)
    signal openWithRequested(var file, string view)
    signal showInFolderRequested(string localPath)
    // A program of one's own for this device, asked from the menu of its descriptor.bin: the
    // item is there only while a host listens. May still change.
    signal programRequested(var file)

    // DeviceFileTransfers.State, in its order.
    readonly property int stateWaiting: 0
    readonly property int stateReading: 1
    readonly property int stateSaved: 2
    readonly property int stateCancelled: 3
    readonly property int stateFailed: 4
    readonly property int stateWriting: 5
    readonly property int stateWritten: 6
    // DeviceFileTransfers.Outcome, as numbers.
    readonly property int outcomeNotChecked: 3
    readonly property int outcomeChanged: 4
    readonly property int outcomeNotKnown: 5
    readonly property int outcomePartial: 8
    readonly property int outcomeFailed: 9

    property bool modelResetting: false
    readonly property var currentIndex: modelResetting ? null : fileTree.selectionModel.currentIndex
    readonly property bool currentIsFile: !modelResetting && !!currentIndex && currentIndex.valid && files.isFile(currentIndex)
    readonly property string currentName: currentIsFile && currentIndex && currentIndex.valid ? files.data(currentIndex, Qt.DisplayRole) : ""
    readonly property int finishedTransfers: transfers.rowCount() - transfers.activeCount

    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    ColumnArrangement {
        id: columnLayout
        objectName: "deviceFilesColumnLayout"
        key: "files"
        columns: [
            {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
            {id: "size", title: qsTr("Size"), kind: "number"},
            {id: "kind", title: qsTr("Kind"), kind: "text", optional: true},
            {id: "access", title: qsTr("Access"), kind: "glyph", optional: true}
        ]
    }
    // The widths the user gave, in pixels at this zoom; a column never takes
    // more than 60 % of the list, so a dock made narrower keeps its names.
    readonly property var userWidths: {
        void columnLayout.revision
        const out = {}
        for (const id of ["name", "size", "kind", "access"]) {
            const ems = columnLayout.widthEms(id)
            if (ems > 0)
                out[id] = id === "name" ? ems * Type.bodyPixels : Math.min(ems * Type.bodyPixels, fileTree.width * 0.6)
        }
        return out
    }
    // One width per column, shared by the heading and every row: the size
    // never under its widest number, the kind never under its title.
    readonly property real sizeWidth: Math.max(Math.ceil(sizeMetrics.advanceWidth) + 4, userWidths.size || 0)
    readonly property real kindWidth: userWidths.kind > 0
        ? Math.max(Math.ceil(kindTitleMetrics.advanceWidth) + 4, userWidths.kind)
        : Math.ceil(Math.max(kindMetrics.advanceWidth, countMetrics.advanceWidth)) + 4
    // What a file is in words, from 360 px; its access as three letters at
    // every width - unless the user showed or hid the column.
    readonly property bool kindByRoom: fileTree.width >= 360
    readonly property bool kindShown: { void columnLayout.revision; return columnLayout.shownWhen("kind", kindByRoom) }
    readonly property bool accessShown: { void columnLayout.revision; return columnLayout.shownWhen("access", panel.accessOffered) }
    readonly property real markWidth: Math.max(columnLeast.mark, userWidths.access || 0)
    QtObject {
        id: columnLeast
        readonly property real mark: Math.ceil(markMetrics.advanceWidth) + 2
    }
    TextMetrics { id: sizeMetrics; font.pointSize: Type.caption; text: "888.8 KiB" }
    TextMetrics { id: kindMetrics; font.pointSize: Type.caption; text: qsTr("Capability") }
    TextMetrics { id: kindTitleMetrics; font.pointSize: Type.caption; text: qsTr("Kind") }
    TextMetrics { id: countMetrics; font.pointSize: Type.caption; text: qsTr("%n files", "", 4096) }
    TextMetrics { id: markMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "rws" }
    // The shown columns in the user's order.
    readonly property var shownOrder: {
        void columnLayout.revision
        return columnLayout.order.filter(function(id) {
            return id === "kind" ? panel.kindShown : id === "access" ? panel.accessShown : true
        })
    }
    // The access letters keep a gutter of their own before them.
    function columnWidth(id) {
        return id === "size" ? sizeWidth : id === "kind" ? kindWidth : id === "access" ? markWidth + Type.padding : 0
    }
    // Name takes what the others leave, or less when the user narrowed it;
    // nameRight is where it ends, from the tree's left edge.
    readonly property real nameRoom: {
        let others = 0
        for (const id of shownOrder)
            if (id !== "name")
                others += columnWidth(id) + Type.padding
        return Math.max(0, fileTree.width - 2 * Type.padding - others)
    }
    readonly property real nameWidth: userWidths.name > 0 ? Math.min(nameRoom, Math.max(Type.nameFloor, userWidths.name))
                                                          : nameRoom
    readonly property real nameRight: Type.padding + nameWidth
    // Where each shown column starts, from the tree's left edge: the heading
    // and every row put their cells there, so a deep row's columns still line
    // up under a narrowed Name.
    readonly property var columnX: {
        const out = {}
        for (const cell of columnCells)
            out[cell.id] = cell.x
        return out
    }
    // The header's columns as laid out now, left to right.
    readonly property var columnCells: {
        const out = []
        let x = Type.padding
        for (const id of shownOrder) {
            if (id === "name") {
                out.push({id: id, x: x, width: nameWidth, title: qsTr("Name"), movable: false, resizable: true,
                          flex: !userWidths.name, min: Type.nameFloor})
                x += nameWidth + Type.padding
                continue
            }
            const width = columnWidth(id)
            const gutter = id === "access" ? Type.padding : 0
            out.push({id: id, x: x + gutter, width: width - gutter,
                      title: id === "size" ? qsTr("Size") : id === "kind" ? qsTr("Kind") : qsTr("Access"),
                      movable: true, resizable: true, fixed: id === "access", label: id === "access" ? "rws" : undefined,
                      min: id === "size" ? Math.ceil(sizeMetrics.advanceWidth) + 4
                         : id === "kind" ? Math.ceil(kindTitleMetrics.advanceWidth) + 4 : columnLeast.mark,
                      max: fileTree.width * 0.6})
            x += width + Type.padding
        }
        return out
    }

    function chosen() {
        if (modelResetting)
            return []
        return currentIndex && currentIndex.valid ? files.selectedFiles(currentIndex) : files.selectedFiles()
    }
    function download() {
        const selection = chosen()
        if (selection.length > 0)
            panel.downloadRequested(selection)
    }
    function openIndex(index) {
        if (modelResetting || !index || !index.valid) return
        const file = files.fileAt(index)
        if (file.path === undefined || (file.sizeKnown && !file.readable))
            return
        if (openable)
            panel.openRequested(file)
        else
            panel.downloadRequested([file])
    }
    function openCurrent() {
        openIndex(currentIndex)
    }
    // At most this many files open from one Enter; with more selected,
    // Enter opens the current file alone.
    readonly property int openAtOnce: 16
    // Enter: on a selected file, every selected file the device lets us read;
    // on any other file, that file; a folder folds or unfolds.
    function activateCurrent() {
        if (modelResetting || !currentIndex || !currentIndex.valid) return
        if (currentIsFile) {
            const selected = files.isSelected(currentIndex) ? files.selectedFiles(currentIndex) : []
            if (!openable)
                download()
            else if (selected.length > 1 && selected.length <= openAtOnce)
                selected.forEach(function(file) { panel.openRequested(file) })
            else
                openCurrent()
        } else if (fileTree.currentRow >= 0) {
            fileTree.toggleExpanded(fileTree.currentRow)
        }
    }
    // The file a host shows is the one that is chosen here, unless several are. The keys stay where they are.
    // May still change.
    function choose(path) {
        // What is meant is not in this list: nothing of it is.
        if (path.length === 0 && !modelResetting && files.selectedCount === 1)
            files.clearSelection()
        const index = modelResetting ? null : files.indexOfPath(path)
        if (!index || !index.valid || files.selectedCount > 1)
            return
        fileTree.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
        files.selectOnly(index)
        setAnchor(index)
        const row = rowOf(index)
        if (row >= 0)
            fileTree.positionViewAtRow(row, TableView.Contain)
    }
    function rowOf(index) {
        return modelResetting || !index || !index.valid ? -1 : fileTree.rowAtIndex(index)
    }
    // The selection, as a file explorer's: the model keeps it, files only,
    // by path across Refresh; a folder row stands for its files. The anchor,
    // where a Shift range starts, is kept as a path: rows move when folders
    // fold and when the list is read again.
    property string anchorPath: ""
    function setAnchor(index) {
        anchorPath = index && index.valid ? files.pathAt(index) : ""
    }
    // The anchor's row now; where it is hidden or gone, `fallback`.
    function anchorRow(fallback) {
        const row = anchorPath.length > 0 ? rowOf(files.indexOfPath(anchorPath)) : -1
        return row >= 0 ? row : fallback
    }
    // The rows shown from one row to another: a file as it is, a folded
    // folder for its readable files; an unfolded folder adds nothing, its
    // rows below speak for it. With `add` the rest stays selected.
    function selectRows(from, to, add) {
        const first = Math.max(0, Math.min(from, to)), last = Math.min(fileTree.rows - 1, Math.max(from, to))
        const indexes = []
        for (let row = first; row <= last; ++row) {
            const index = fileTree.index(row, 0)
            if (files.isFile(index) || !fileTree.isExpanded(row))
                indexes.push(index)
        }
        files.selectIndexes(indexes, add)
    }
    function rowClicked(index, row, modifiers) {
        const before = fileTree.currentRow
        fileTree.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
        if (modifiers & Qt.ShiftModifier) {
            // No anchor, or one now hidden: the range starts where the
            // current row was, and that is the anchor from now on.
            let from = anchorRow(-1)
            if (from < 0) {
                from = before >= 0 ? before : row
                setAnchor(fileTree.index(from, 0))
            }
            selectRows(from, row, modifiers & Qt.ControlModifier)
            return
        }
        if (modifiers & Qt.ControlModifier)
            files.toggleSelected(index)
        else
            files.selectOnly(index)
        setAnchor(index)
    }
    // A key moves the current row to `row` and the selection with it; Shift
    // extends from the anchor; Ctrl moves alone.
    function moveTo(row, modifiers) {
        if (fileTree.rows === 0)
            return
        row = Math.max(0, Math.min(fileTree.rows - 1, row))
        const index = fileTree.index(row, 0)
        const anchored = anchorRow(-1)
        const from = anchored >= 0 ? anchored : fileTree.currentRow >= 0 ? fileTree.currentRow : row
        fileTree.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
        fileTree.positionViewAtRow(row, TableView.Contain)
        if (modifiers & Qt.ShiftModifier) {
            // No anchor, or one now hidden: the range grows from where it
            // started, never slides with the current row.
            if (anchored < 0)
                setAnchor(fileTree.index(from, 0))
            selectRows(from, row, false)
        } else if (!(modifiers & Qt.ControlModifier)) {
            files.selectOnly(index)
            setAnchor(index)
        }
    }
    function moveCurrent(step, modifiers) {
        moveTo((fileTree.currentRow < 0 ? (step > 0 ? -1 : fileTree.rows) : fileTree.currentRow) + step, modifiers)
    }
    // Page Up and Page Down: the rows that fit, less one kept in view.
    readonly property int pageRows: Math.max(1, Math.floor(fileTree.height / Type.rowHeight) - 1)
    function isExpanded(index) {
        const row = index ? rowOf(index) : -1
        return row >= 0 && fileTree.isExpanded(row)
    }
    function toggleFolder(index) {
        const row = rowOf(index)
        if (row >= 0)
            fileTree.toggleExpanded(row)
    }
    // In a quiet list "all" is without the connection's own files, where there are others.
    readonly property bool ownApart: quiet && !files.systemOnly
    function allReadable() {
        return ownApart ? files.filesUnder().filter(file => !file.path.startsWith("/telemetry/")) : files.filesUnder()
    }
    function selectEverything() {
        if (ownApart)
            files.selectIndexes(allReadable().map(file => files.indexOfPath(file.path)), false)
        else
            files.selectAll()
    }
    // In a turn of its own, once the rows are there. It goes with the panel, which may be gone by then.
    Timer { id: unfolding; interval: 0; onTriggered: panel.unfold() }
    // All folders open, but for that one.
    function unfold() {
        if (!fileTree || !files)
            return
        if (!ownApart) {
            fileTree.expandRecursively()
            return
        }
        for (let top = files.rowCount() - 1; top >= 0; --top) {
            const index = files.index(top, 0)
            if (files.pathAt(index) !== "/telemetry" && rowOf(index) >= 0)
                fileTree.expandRecursively(rowOf(index))
        }
    }
    // Copy path on a file or folder; on a selection, every selected path, one a line.
    function copyPaths(kind, file) {
        if (modelResetting) return
        if (kind === "selection") {
            Clipboard.setText(files.selectedPaths().join("\n"))
        } else if (kind === "file") {
            if (file && typeof file.path === "string")
                Clipboard.setText(file.path)
        } else if (kind === "folder" && currentIndex && currentIndex.valid) {
            const path = files.pathAt(currentIndex)
            if (path.length > 0)
                Clipboard.setText(path)
        }
    }
    function showProperties(index) {
        if (modelResetting || !index || !index.valid) return
        const file = files.fileAt(index)
        if (file.path === undefined)
            return
        propertiesPopup.file = file
        const row = rowOf(index)
        // The popup stands beside its row: a row not wholly in view - scrolled
        // away or cut by an edge - is brought to the middle first.
        if (row >= 0) {
            const shown = fileTree.itemAtCell(Qt.point(0, row))
            const top = shown ? shown.y - fileTree.contentY : -1
            if (!shown || top < 0 || top + shown.height > fileTree.height) {
                fileTree.positionViewAtRow(row, TableView.AlignVCenter)
                fileTree.forceLayout()
            }
        }
        const item = row >= 0 ? fileTree.itemAtCell(Qt.point(0, row)) : null
        const below = item ? item.mapToItem(panel, 24, item.height) : Qt.point(24, 48)
        const above = item ? item.mapToItem(panel, 24, 0) : below
        // Bound to the popup's own size, which settles only once it has laid
        // out the new file: under its row, or above it - its bottom 4 px
        // over the row's top - where there is no room below.
        const found = !!item
        propertiesPopup.x = Qt.binding(function() {
            return Math.min(below.x, Math.max(0, panel.width - propertiesPopup.width - 8))
        })
        propertiesPopup.y = Qt.binding(function() {
            const height = propertiesPopup.height
            return !found || below.y + height <= panel.height ? below.y : Math.max(0, above.y - height - 4)
        })
        propertiesPopup.open()
    }
    // The keyboard goes back to the tree after a menu or the properties.
    function returnFocus() {
        Qt.callLater(function() { if (fileTree && fileTree.visible) fileTree.forceActiveFocus() })
    }
    // The menu for the row at index, or for empty space with an invalid index;
    // at x, y in `from`'s coordinates. Right-clicking makes that row current,
    // as in a file explorer; a selected file among two or more selected acts
    // on the selection.
    function openMenu(index, from, x, y) {
        if (modelResetting) return
        let kind = "empty"
        if (index && index.valid) {
            fileTree.selectionModel.setCurrentIndex(index, ItemSelectionModel.NoUpdate)
            // As in a file explorer: a right click on a file outside the
            // selection selects that file. A folder has its own menu.
            if (files.isFile(index) && !files.isSelected(index)) {
                files.selectOnly(index)
                setAnchor(index)
            }
            kind = !files.isFile(index) ? "folder"
                 : files.isSelected(index) && files.selectedCount > 1 ? "selection" : "file"
        }
        fileMenu.kind = kind
        fileMenu.index = index
        fileMenu.file = kind === "file" || kind === "selection" ? files.fileAt(index) : ({})
        fileMenu.openAt(from, x, y)
    }
    // The Menu key and Shift+F10: the menu under the current row.
    function openMenuForCurrent() {
        const row = fileTree.currentRow
        const item = row >= 0 ? fileTree.itemAtCell(Qt.point(0, row)) : null
        if (item)
            openMenu(currentIndex, item, 16, item.height)
        else
            openMenu(null, fileTree, 16, 16)
    }

    // Release plain indexes while their nodes still exist. Popup close handlers
    // may publish/focus synchronously, so no old menu target survives close().
    function clearModelTargets() {
        if (fileMenu) {
            fileMenu.index = undefined
            fileMenu.kind = "empty"
            fileMenu.file = ({})
        }
        if (propertiesPopup) propertiesPopup.file = ({})
        if (fileTree && fileTree.selectionModel) fileTree.selectionModel.clear()
        if (fileMenu) fileMenu.close()
        if (propertiesPopup) propertiesPopup.close()
    }
    onFilesChanged: {
        modelResetting = true
        clearModelTargets()
        anchorPath = ""
        modelResetting = false
    }
    Connections {
        target: panel.files
        function onModelAboutToBeReset() {
            panel.modelResetting = true
            panel.clearModelTargets()
        }
        function onModelReset() {
            panel.clearModelTargets()
            panel.modelResetting = false
            unfolding.restart()
        }
        function onStateChanged() {
            if (!panel.files.available) {
                panel.clearModelTargets()
                panel.anchorPath = ""
            }
        }
    }

    DeviceFileMenu {
        id: fileMenu
        panel: panel
    }
    DeviceFileProperties {
        id: propertiesPopup
        files: panel.files
        onClosedBack: panel.returnFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // One row: what is listed or selected, then Download and Refresh as
        // pictograms, as an IDE's explorer carries its actions in its header.
        RowLayout {
            objectName: "deviceFilesHeader"
            visible: panel.headerShown
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.tight
            Layout.topMargin: Type.tight
            Layout.bottomMargin: Type.tight
            spacing: Type.tight

            Label {
                objectName: "deviceFilesSummary"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: !panel.files.available ? ""
                    : panel.files.loading ? (panel.files.fileCount > 0 ? qsTr("Refreshing…")
                                                                       : qsTr("Reading the list of files…"))
                    : panel.files.selectedCount === 1
                    ? qsTr("1 file selected · %1").arg(panel.files.formatSize(panel.files.selectedBytes))
                    : panel.files.selectedCount > 1
                    ? qsTr("%n files selected · %1", "", panel.files.selectedCount).arg(panel.files.formatSize(panel.files.selectedBytes))
                    : panel.files.fileCount === 1 ? qsTr("1 file") : qsTr("%n files", "", panel.files.fileCount)
            }
            IconToolButton {
                objectName: "deviceFilesDownload"
                iconName: "download"
                visible: panel.files.available && panel.files.fileCount > 0
                // The selected files the device lets us read; with none
                // selected, the current file. What is left out says so.
                readonly property int readable: panel.files.selectedReadable
                readonly property int skipped: panel.files.selectedCount - readable
                text: panel.files.selectedCount > 0 && readable === 0
                    ? qsTr("Download… (the selected files can't be read)")
                    : skipped > 0
                    ? qsTr("Download %n files… (%1 can't be read)", "", readable).arg(skipped)
                    : readable > 1 ? qsTr("Download %n files…", "", readable)
                    : readable === 1 ? qsTr("Download 1 file…")
                    : panel.currentIsFile ? qsTr("Download %1…").arg(panel.files.called(panel.files.pathAt(panel.currentIndex)))
                    : qsTr("Download…")
                shortcutText: qsTr("Ctrl+S")
                enabled: readable > 0 || (panel.files.selectedCount === 0 && panel.currentIsFile)
                onClicked: panel.download()
            }
            IconToolButton {
                objectName: "deviceFilesRefresh"
                iconName: "refresh"
                visible: panel.files.available
                text: qsTr("Read the list again")
                shortcutText: qsTr("Ctrl+R")
                enabled: !panel.files.loading
                onClicked: panel.files.refresh()
            }
        }

        ProgressLine {
            objectName: "deviceFilesListProgress"
            Layout.fillWidth: true
            progress: -1
            running: panel.files.loading
            reducedMotion: panel.reducedMotion
            description: qsTr("Reading the list of files")
        }

        Label {
            objectName: "deviceFilesNotConnected"
            visible: !panel.files.available
            Layout.fillWidth: true
            Layout.margins: Type.groupSpacing
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Theme.textSecondary
            text: panel.quiet ? qsTr("Not connected. The files of the device are listed here.")
                              : qsTr("Connect to see the device's files.")
        }
        // Without the panel's own header nothing else says it.
        Label {
            objectName: "deviceFilesReading"
            visible: !panel.headerShown && panel.files.available && panel.files.loading && panel.files.fileCount === 0
            Layout.fillWidth: true
            Layout.margins: Type.groupSpacing
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Theme.textSecondary
            text: qsTr("Reading the list of files…")
        }

        RowLayout {
            objectName: "deviceFilesError"
            visible: panel.files.available && panel.files.problem.length > 0
            Layout.fillWidth: true
            Layout.margins: Type.padding
            spacing: Type.padding

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.error
                text: qsTr("Could not read the list of files: %1.").arg(panel.files.problem)
            }
            Button {
                objectName: "deviceFilesTryAgain"
                text: qsTr("Try again")
                onClicked: panel.files.refresh()
            }
        }

        Label {
            objectName: "deviceFilesTruncated"
            visible: panel.files.available && !panel.files.loading && panel.files.truncated
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.warning
            text: qsTr("The device lists more files than the panel holds; the first %1 are shown.")
                .arg(panel.files.maxFiles)
        }

        Label {
            objectName: "deviceFilesEmpty"
            visible: panel.files.available && !panel.files.loading
                && panel.files.problem.length === 0 && panel.files.fileCount === 0
            Layout.fillWidth: true
            Layout.margins: Type.groupSpacing
            horizontalAlignment: Text.AlignHCenter
            color: Theme.textSecondary
            text: qsTr("This device has no files.")
        }

        // The columns' titles, at the rows' widths, on an opaque strip with a
        // hairline: a row scrolled half away under it never reads as drawn
        // through it.
        Rectangle {
            visible: fileTree.visible
            Layout.fillWidth: true
            Layout.preferredHeight: heading.implicitHeight + 1
            z: 1
            color: Theme.surfaceWindow
            // The titles where the rows' cells stand (columnX), at their widths.
            Item {
                id: heading
                objectName: "deviceFilesHeading"
                z: 1 // the resize guide crosses the hairline
                visible: fileTree.visible
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                implicitHeight: nameHeading.implicitHeight

                Label {
                    id: nameHeading
                    objectName: "deviceFilesNameHeading"
                    x: Type.padding
                    width: panel.nameWidth
                    elide: Text.ElideRight
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                    text: qsTr("Name")
                }
                Label {
                    objectName: "deviceFilesSizeHeading"
                    x: panel.columnX.size || 0
                    width: panel.sizeWidth
                    horizontalAlignment: Text.AlignRight
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                    text: qsTr("Size")
                }
                Label {
                    objectName: "deviceFilesKindHeading"
                    visible: panel.kindShown
                    x: panel.columnX.kind || 0
                    width: panel.kindWidth
                    elide: Text.ElideRight
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                    text: qsTr("Kind")
                }
                // The access letters' column, named by its letters.
                Label {
                    objectName: "deviceFilesAccessHeading"
                    visible: panel.accessShown
                    x: panel.columnX.access || 0
                    width: panel.markWidth
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    color: Theme.textMuted
                    text: "rws"
                    HoverHandler { id: accessHeadingHover }
                    ToolTip.visible: accessHeadingHover.hovered
                    ToolTip.delay: 300
                    ToolTip.text: qsTr("Access: r can be read, w can be written, s keeps what is written across a restart.")
                    Accessible.name: qsTr("Access")
                }
            }
            // CO-1: drag a gap to size a column, a title to move it,
            // right-click for the columns; one Tab stop for the keys.
            ColumnHeader {
                objectName: "deviceFilesColumnHeader"
                anchors.fill: parent
                layout: columnLayout
                cells: panel.columnCells
                gap: Type.padding
                spare: {
                    const last = panel.columnCells[panel.columnCells.length - 1]
                    return last ? Math.max(0, fileTree.width - Type.padding - last.x - last.width) : 0
                }
                guideHeight: fileTree.height
                automatic: ({kind: panel.kindByRoom, access: panel.accessOffered})
                onLeave: fileTree.forceActiveFocus()
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.outlineVariant
            }
        }

        HouseTree {
            id: fileTree
            objectName: "deviceFilesTree"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: panel.files.available && panel.files.fileCount > 0
            model: panel.files
            // The selection is the model's (the panel's gestures): the view's
            // own would take Ctrl+click for itself. It keeps only the current row.
            selectionBehavior: TableView.SelectionDisabled
            // Scrolled at once, as an IDE's list is: a row brought into view
            // is where it will stay, so Properties can stand beside it.
            animate: false
            // The keys come into the list: the ring on its first row says so, and nothing is selected by it.
            onActiveFocusChanged: {
                if (activeFocus && rows > 0 && !panel.modelResetting && !selectionModel.currentIndex.valid)
                    selectionModel.setCurrentIndex(index(0, 0), ItemSelectionModel.NoUpdate)
            }

            // Space and Ctrl+Space: the current row in or out of the selection.
            Keys.onSpacePressed: function(event) {
                const index = fileTree.selectionModel.currentIndex
                if (index.valid) {
                    panel.files.toggleSelected(index)
                    panel.setAnchor(index)
                    event.accepted = true
                }
            }
            Keys.onEscapePressed: function(event) {
                event.accepted = panel.files.selectedCount > 0
                if (event.accepted)
                    panel.files.clearSelection()
            }
            Keys.onUpPressed: function(event) { panel.moveCurrent(-1, event.modifiers) }
            Keys.onDownPressed: function(event) { panel.moveCurrent(1, event.modifiers) }
            Keys.onReturnPressed: function(event) {
                if (event.modifiers & Qt.AltModifier)
                    panel.showProperties(panel.currentIndex)
                else
                    panel.activateCurrent()
            }
            Keys.onEnterPressed: panel.activateCurrent()
            // Ctrl+S is Download here: claimed before a window's own Ctrl+S
            // (a host's Save) can take it.
            Keys.onShortcutOverride: function(event) {
                event.accepted = (event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.ShiftModifier)
                                 && event.key === Qt.Key_S
            }
            Keys.onPressed: function(event) {
                const control = event.modifiers & Qt.ControlModifier
                const shift = event.modifiers & Qt.ShiftModifier
                const alt = event.modifiers & Qt.AltModifier
                if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && shift)) {
                    panel.openMenuForCurrent()
                } else if (control && event.key === Qt.Key_S) {
                    panel.download()
                } else if (alt && shift && event.key === Qt.Key_C) {
                    panel.copyPaths(panel.currentIsFile && panel.currentIndex && panel.currentIndex.valid
                                    && panel.files.isSelected(panel.currentIndex) && panel.files.selectedCount > 1 ? "selection"
                                    : panel.currentIsFile ? "file" : "folder",
                                    panel.currentIsFile && panel.currentIndex && panel.currentIndex.valid
                                        ? panel.files.fileAt(panel.currentIndex) : ({}))
                } else if (control && shift && event.key === Qt.Key_A) {
                    panel.files.clearSelection()
                } else if (control && event.key === Qt.Key_A) {
                    panel.selectEverything()
                } else if (event.key === Qt.Key_Home) {
                    panel.moveTo(0, event.modifiers)
                } else if (event.key === Qt.Key_End) {
                    panel.moveTo(fileTree.rows - 1, event.modifiers)
                } else if (event.key === Qt.Key_PageUp) {
                    panel.moveTo(fileTree.currentRow - panel.pageRows, event.modifiers)
                } else if (event.key === Qt.Key_PageDown) {
                    panel.moveTo(fileTree.currentRow + panel.pageRows, event.modifiers)
                } else if (control && event.key === Qt.Key_R) {
                    if (panel.files.available && !panel.files.loading)
                        panel.files.refresh()
                } else {
                    return
                }
                event.accepted = true
            }
            // Right unfolds and Left folds a folder on every Qt the panel runs on.
            Keys.onRightPressed: function(event) {
                const row = fileTree.currentRow
                event.accepted = row >= 0 && !panel.currentIsFile && !fileTree.isExpanded(row)
                if (event.accepted)
                    fileTree.expand(row)
            }
            Keys.onLeftPressed: function(event) {
                const row = fileTree.currentRow
                event.accepted = row >= 0 && !panel.currentIsFile && fileTree.isExpanded(row)
                if (event.accepted)
                    fileTree.collapse(row)
            }

            delegate: DeviceFileRow {
                sizeWidth: panel.sizeWidth
                kindWidth: panel.kindWidth
                kindShown: panel.kindShown
                accessShown: panel.accessShown
                markWidth: panel.markWidth
                quiet: panel.quiet
                columnX: panel.columnX
                nameRight: panel.nameRight
                onRowClicked: function(index, row, modifiers) { panel.rowClicked(index, row, modifiers) }
                onOpenRequested: function(index) { panel.openIndex(index) }
                onContextMenuRequested: function(index, x, y) { panel.openMenu(index, this, x, y) }
            }
            // A right click below the rows: the menu for the whole list.
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: function(point) {
                    if (fileTree.cellAtPosition(point.position.x, point.position.y, true).y < 0)
                        panel.openMenu(null, fileTree, point.position.x, point.position.y)
                }
            }
            Component.onCompleted: unfolding.restart()
        }

        Label {
            objectName: "deviceFilesSystemOnly"
            visible: panel.files.available && !panel.files.loading && panel.files.systemOnly
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.textMuted
            text: panel.quiet ? qsTr("Only the connection's own files. The firmware has to offer a log or a settings file by its name:")
                              : qsTr("Only system files so far. Logs and settings appear here when the firmware registers them.")
        }
        // The line of the firmware, and where more of it stands.
        CodeLine {
            objectName: "deviceFilesHowCode"
            visible: panel.quiet && panel.files.available && !panel.files.loading && panel.files.systemOnly
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.topMargin: Type.tight
            code: 'resource::file("/logs/events.csv", events)'
        }
        LinkButton {
            objectName: "deviceFilesHow"
            visible: panel.quiet && panel.files.available && !panel.files.loading && panel.files.systemOnly
            Layout.leftMargin: Type.padding - Type.tight
            Layout.bottomMargin: Type.tight
            font.pointSize: Type.caption
            text: qsTr("How a firmware offers a file")
            onClicked: Qt.openUrlExternally("https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/Resources.md")
        }

        // Made only while shown here: a host that docks Transfers apart
        // (transfersShown: false) keeps no second list to update.
        Loader {
            objectName: "deviceFilesTransfersPanel"
            active: panel.transfersShown
            visible: active && !!item && item.count > 0
            Layout.fillWidth: true
            Layout.preferredHeight: item ? item.implicitHeight : 0
            sourceComponent: DeviceTransfersPanel {
                transfers: panel.transfers
                reducedMotion: panel.reducedMotion
                onShowInFolderRequested: function(localPath) { panel.showInFolderRequested(localPath) }
            }
        }
    }
}
