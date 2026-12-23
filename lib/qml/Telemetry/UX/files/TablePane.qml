// The Viewer's Table mode: a CSV's rows under its headings. A heading sorts
// its column - ascending, descending, then the file's order - numbers as
// numbers and words in natural order; Filter keeps the rows containing a
// text; Find walks the shown cells. The user moves, sizes and hides the
// columns from the header (CO-1), kept for every file with the same
// headings; a hidden column is out of the rows, Filter, Find and Copy too.
// Read-only. MIT.
//
// The host gives `content`, a FileContent; its `rows` is the model. Keys:
// Ctrl+F find (Enter / F3 next, Shift+Enter / Shift+F3 previous), Ctrl+L
// filter, Ctrl+C copy the cell, Menu / Shift+F10 the menu.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

FocusScope {
    id: pane
    objectName: "tablePane"

    required property var content
    readonly property var rows: content ? content.rows : null
    readonly property alias view: table
    // The text the last search was for: typing a new one waits, Enter on it does not.
    property string lastFound: ""

    function focusContent() { table.forceActiveFocus() }
    // A heading is never cut: a column is as wide as its widest cell or its heading.
    FontMetrics {
        id: headingMetrics
        font.weight: Type.headingWeight
    }
    function current() { return table.selectionModel.currentIndex }
    function showCell(row, column) {
        if (row < 0)
            return
        table.selectionModel.setCurrentIndex(rows.index(row, column), ItemSelectionModel.NoUpdate)
        table.positionViewAtCell(Qt.point(column, row), TableView.Contain)
    }
    // A pause in typing before a large table is filtered or searched.
    Timer {
        id: filterLater
        interval: 200
        onTriggered: pane.rows.setFilter(filterField.text)
    }
    Timer {
        id: findLater
        interval: 200
        onTriggered: pane.findNext(true)
    }
    function findNext(forward) {
        if (findBar.text.length === 0) {
            rows.clearFind()
            findBar.message = ""
            return
        }
        const at = current()
        findLater.stop()
        lastFound = findBar.text
        const found = rows.find(findBar.text, forward, at.valid ? at.row : 0, at.valid ? at.column : 0)
        findBar.message = found.message
        showCell(found.row, found.column)
    }
    function openFind() { findBar.open() }
    function copyCell() {
        const at = current()
        if (at.valid)
            Clipboard.setText(rows.cellText(at.row, at.column))
    }

    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    // The file's columns, named by their headings: an empty heading by its
    // place, a repeated one with its count. One arrangement per set of
    // headings, so files of one format - a logger's day after day - share it.
    readonly property var fileColumns: rows && rows.fileColumns !== undefined ? rows.fileColumns : []
    readonly property var columnIds: {
        const out = [], seen = {}
        for (let i = 0; i < fileColumns.length; ++i) {
            let name = fileColumns[i].heading.length > 0 ? fileColumns[i].heading : qsTr("Column %1").arg(i + 1)
            seen[name] = (seen[name] || 0) + 1
            out.push(seen[name] > 1 ? qsTr("%1 (%2)").arg(name).arg(seen[name]) : name)
        }
        return out
    }
    ColumnArrangement {
        id: columnLayout
        objectName: "tableColumnLayout"
        key: pane.columnIds.length > 0 ? "viewer.table." + Qt.md5(pane.columnIds.join("\u001f")).slice(0, 12) : ""
        // Any column may be hidden but the file's first.
        columns: pane.columnIds.map(function(id, i) {
            return {id: id, title: id, kind: pane.fileColumns[i].numeric ? "number" : "text", optional: i > 0}
        })
    }
    // The shown columns, as the file's columns in the user's order, go to
    // the model; the view and every action on it see only those.
    function applyOrder() {
        if (!rows || typeof rows.setColumnOrder !== "function")
            return
        const order = []
        for (const id of columnLayout.order) {
            const at = columnIds.indexOf(id)
            if (at >= 0 && columnLayout.shownWhen(id, true))
                order.push(at)
        }
        rows.setColumnOrder(order)
    }
    // Applied once the arrangement has the file's columns: a new file changes
    // the ids before the arrangement has read its key and columns. A timer
    // of the pane's own, not Qt.callLater: closing the tab takes it along.
    Timer {
        id: arrangeLater
        interval: 0
        onTriggered: pane.applyArranged()
    }
    Connections {
        target: columnLayout
        function onChanged() { arrangeLater.restart() }
    }
    onColumnIdsChanged: arrangeLater.restart()
    function applyArranged() {
        applyOrder()
        if (table)
            table.forceLayout()
    }
    // The id of the column shown at column.
    function idAt(column) {
        const file = rows && typeof rows.fileColumn === "function" ? rows.fileColumn(column) : column
        return file >= 0 && file < columnIds.length ? columnIds[file] : ""
    }
    // A width the user gave, in pixels at this zoom, or 0.
    function userWidth(id) {
        const ems = id.length > 0 ? columnLayout.widthEms(id) : -1
        return ems > 0 ? Math.min(ems * Type.bodyPixels, Math.max(420, table.width * 0.6)) : 0
    }
    // The header's columns as laid out now, left to right: those the view
    // has made (the ones in view), from its own heading cells, in the
    // gestures' pixels; column is where each is shown in the model.
    property int cellsTick: 0
    readonly property var columnCells: {
        void cellsTick
        void columnLayout.revision
        const out = []
        if (!rows || header.columns === 0)
            return out
        for (let column = Math.max(0, header.leftColumn); column <= header.rightColumn; ++column) {
            const item = header.itemAtCell(Qt.point(column, 0))
            if (!item)
                continue
            const at = item.mapToItem(columnHeader, 0, 0)
            const id = idAt(column)
            // A number column never under its widest cell, no column under
            // its heading.
            const heading = Math.ceil(headingMetrics.advanceWidth(rows.heading(column))) + 28
            const cells = rows.numeric(column) ? table.implicitColumnWidth(column) : 0
            out.push({id: id, column: column, x: at.x, width: item.width, title: id, movable: true, resizable: true,
                      min: Math.max(24, heading, cells), max: Math.max(420, table.width * 0.6)})
        }
        return out
    }

    Shortcut {
        sequence: "Ctrl+F"
        // Only while the table has the keyboard: elsewhere these keys are others'.
        enabled: pane.visible && pane.activeFocus
        onActivated: findBar.open()
    }
    Shortcut {
        sequence: "F3"
        enabled: pane.visible && pane.activeFocus && findBar.text.length > 0
        onActivated: pane.findNext(true)
    }
    Shortcut {
        sequence: "Shift+F3"
        enabled: pane.visible && pane.activeFocus && findBar.text.length > 0
        onActivated: pane.findNext(false)
    }
    Shortcut {
        sequence: "Ctrl+L"
        enabled: pane.visible && pane.activeFocus
        onActivated: {
            filterField.forceActiveFocus()
            filterField.selectAll()
        }
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: pane.visible && table.activeFocus
        onActivated: pane.copyCell()
    }

    Menu {
        id: contextMenu
        objectName: "tableMenu"
        MenuItem {
            text: qsTr("&Copy cell\tCtrl+C")
            enabled: pane.current().valid
            onTriggered: pane.copyCell()
        }
        MenuItem {
            text: qsTr("Copy &row")
            enabled: pane.current().valid
            onTriggered: Clipboard.setText(pane.rows.rowText(pane.current().row, "tsv"))
        }
        Menu {
            title: filterField.text.length > 0 ? qsTr("Copy shown rows a&s") : qsTr("Copy a&ll as")
            MenuItem { text: qsTr("&CSV"); onTriggered: Clipboard.setText(pane.rows.shownText("csv")) }
            MenuItem { text: qsTr("&TSV (for a spreadsheet)"); onTriggered: Clipboard.setText(pane.rows.shownText("tsv")) }
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("&Find…\tCtrl+F")
            onTriggered: findBar.open()
        }
        MenuItem {
            text: qsTr("F&ilter rows…\tCtrl+L")
            onTriggered: {
                filterField.forceActiveFocus()
                filterField.selectAll()
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "tableSortAscending"
            readonly property int column: pane.current().valid ? pane.current().column : -1
            text: column < 0 ? qsTr("Sort &ascending") : qsTr("Sort &ascending by %1").arg(pane.rows.heading(column))
            enabled: column >= 0
            checkable: true
            checked: column >= 0 && pane.rows.sortedColumn === column && !pane.rows.descending
            onTriggered: pane.rows.sortColumn(column, false)
        }
        MenuItem {
            objectName: "tableSortDescending"
            readonly property int column: pane.current().valid ? pane.current().column : -1
            text: column < 0 ? qsTr("Sort &descending") : qsTr("Sort &descending by %1").arg(pane.rows.heading(column))
            enabled: column >= 0
            checkable: true
            checked: column >= 0 && pane.rows.sortedColumn === column && pane.rows.descending
            onTriggered: pane.rows.sortColumn(column, true)
        }
        MenuItem {
            objectName: "tableClearSort"
            text: qsTr("Clear sort (file &order)")
            enabled: pane.rows && pane.rows.sortedColumn >= 0
            onTriggered: pane.rows.clearSort()
        }
        onClosed: table.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Filter: only the rows with this text in some cell.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            spacing: Type.padding
            Label {
                text: qsTr("Filter")
                color: Theme.textSecondary
            }
            TextField {
                id: filterField
                objectName: "tableFilter"
                Layout.fillWidth: true
                Layout.maximumWidth: 260
                placeholderText: qsTr("Filter rows (Ctrl+L)")
                Accessible.name: qsTr("Filter rows")
                onTextChanged: filterLater.restart()
                // Enter filters at once.
                onAccepted: {
                    filterLater.stop()
                    pane.rows.setFilter(text)
                }
                Keys.onEscapePressed: {
                    text = ""
                    table.forceActiveFocus()
                }
            }
            ToolButton {
                objectName: "tableFilterClear"
                visible: filterField.text.length > 0
                flat: true
                implicitWidth: Type.rowHeight
                implicitHeight: Type.rowHeight
                text: qsTr("×")
                Accessible.name: qsTr("Clear filter")
                ToolTip.visible: hovered || visualFocus
                ToolTip.text: qsTr("Clear filter (Esc)")
                onClicked: {
                    filterField.text = ""
                    table.forceActiveFocus()
                }
            }
            Label {
                objectName: "tableShown"
                color: Theme.textSecondary
                font.pointSize: Type.caption
                text: !pane.rows ? ""
                    : pane.rows.shownRows === pane.rows.totalRows
                      ? (pane.rows.totalRows === 1 ? qsTr("1 row") : qsTr("%1 rows").arg(pane.rows.totalRows))
                      : qsTr("%1 of %2 rows").arg(pane.rows.shownRows).arg(pane.rows.totalRows)
            }
            Item { Layout.fillWidth: true }
        }

        FindBar {
            id: findBar
            objectName: "tableFind"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            countText: !pane.rows || pane.rows.matchCount === 0 ? ""
                     : pane.rows.matchesCapped ? qsTr("%1 of %2+").arg(pane.rows.matchIndex).arg(pane.rows.matchCount)
                     : qsTr("%1 of %2").arg(pane.rows.matchIndex).arg(pane.rows.matchCount)
            // Typing waits for a pause; Enter, F3, Next and Previous go at once.
            onFindRequested: function(forward) {
                if (forward && findBar.field.activeFocus && findBar.text !== pane.lastFound)
                    findLater.restart()
                else
                    pane.findNext(forward)
            }
            onClosed: {
                pane.rows.clearFind()
                table.forceActiveFocus()
            }
        }

        // The headings: a click sorts by the column, the arrow says which way;
        // over them the gestures that arrange the columns (CO-1).
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: header.implicitHeight
            z: 1 // the resize guide lies over the rows
            HorizontalHeaderView {
                id: header
                objectName: "fileViewerTableHeader"
                anchors.fill: parent
                syncView: table
                clip: true
                // The header's cells moved: the gestures' columns follow them.
                onContentXChanged: pane.cellsTick++
                onLayoutChanged: pane.cellsTick++
                delegate: Rectangle {
                    id: heading
                    required property int column
                    required property string display
                    readonly property bool sorted: pane.rows && pane.rows.sortedColumn === column
                    readonly property bool numeric: pane.rows && pane.rows.numeric(column)
                    implicitWidth: Math.max(72, title.implicitWidth + 32)
                    implicitHeight: Type.rowHeight
                    color: hover.hovered ? Theme.stateHover : Theme.surfaceBar
                    Accessible.role: Accessible.ColumnHeader
                    Accessible.name: !sorted ? display
                                   : pane.rows.descending ? qsTr("%1, sorted descending").arg(display)
                                   : qsTr("%1, sorted ascending").arg(display)
                    Label {
                        id: title
                        anchors.fill: parent
                        // Over its cells' text at any zoom; the other side is the arrow's.
                        anchors.leftMargin: heading.numeric ? 20 : Type.padding
                        anchors.rightMargin: heading.numeric ? Type.padding : 20
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: heading.numeric ? Text.AlignRight : Text.AlignLeft
                        elide: Text.ElideRight
                        font.weight: Type.headingWeight
                        color: Theme.textPrimary
                        text: heading.display
                    }
                    Label {
                        x: heading.numeric ? 6 : parent.width - width - 6
                        anchors.verticalCenter: parent.verticalCenter
                        visible: heading.sorted
                        // Quiet: the accent belongs to the current file tab.
                        color: Theme.textSecondary
                        font.pointSize: Type.caption
                        text: pane.rows && pane.rows.descending ? "▾" : "▴"
                        Accessible.ignored: true
                    }
                    HoverHandler { id: hover }
                    TapHandler {
                        onTapped: pane.rows.sortBy(heading.column)
                    }
                    ToolTip.visible: hover.hovered
                    // What the next click does.
                    ToolTip.text: !heading.sorted ? qsTr("Sort ascending by %1").arg(heading.display)
                                : !pane.rows.descending ? qsTr("Sort descending by %1").arg(heading.display)
                                : qsTr("Back to file order")
                }
            }
            // Drag a gap to size a column, a title to move it, right-click for
            // the columns and Reset; one Tab stop. Enter on a title sorts by it,
            // as a click does.
            ColumnHeader {
                id: columnHeader
                objectName: "tableColumnHeader"
                anchors.fill: parent
                layout: columnLayout
                cells: pane.columnCells
                gap: table.columnSpacing
                scrolls: true
                guideHeight: table.height
                onActivated: function(id) {
                    const column = pane.columnCells.findIndex(function(cell) { return cell.id === id })
                    if (column >= 0)
                        pane.rows.sortBy(pane.columnCells[column].column)
                }
                onLeave: table.forceActiveFocus()
            }
        }

        TableView {
            id: table
            // A zoom changes the row height: the rows already laid out follow it.
            Connections {
                target: Type
                function onRowHeightChanged() { Qt.callLater(function() { if (table) table.forceLayout() }) }
            }
            objectName: "fileViewerTable"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            columnSpacing: 1
            rowSpacing: 1
            activeFocusOnTab: true
            focus: true
            keyNavigationEnabled: true
            selectionModel: ItemSelectionModel { model: table.model }
            // Tab leaves the view and the arrows move within it, as in any
            // grid; TableView itself would step through every cell first (S4-E).
            Keys.onTabPressed: table.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            Keys.onBacktabPressed: table.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            // Only while the table is shown: a hidden tab keeps no cells.
            model: pane.visible ? pane.rows : null
            columnWidthProvider: function(column) {
                const cells = table.implicitColumnWidth(column)
                // The user's width, never under a number column's widest number.
                const user = pane.userWidth(pane.idAt(column))
                if (user > 0)
                    return Math.max(user, pane.rows && pane.rows.numeric(column) ? cells : 0, 24)
                const heading = pane.rows ? headingMetrics.advanceWidth(pane.rows.heading(column)) + 40 : 0
                return Math.min(420, Math.max(cells, heading, 72))
            }
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                    const at = pane.current()
                    const cell = at.valid ? table.itemAtIndex(at) : null
                    contextMenu.popup(cell ? cell : table, 16, cell ? cell.height : 16)
                    event.accepted = true
                }
            }
            delegate: Rectangle {
                id: tableCell
                required property string display
                required property int row
                required property int column
                required property bool current
                // A cell Find would land on, while Find is open.
                readonly property bool match: findBar.visible && findBar.text.length > 0 &&
                                              display.toLowerCase().indexOf(findBar.text.toLowerCase()) >= 0
                implicitWidth: Math.min(360, Math.max(72, cell.implicitWidth + 16))
                implicitHeight: Type.rowHeight
                color: match ? Theme.infoContainer : row % 2 ? Theme.surfaceAlternate : Theme.surface
                border.width: current ? 2 : match ? 1 : 0
                border.color: current ? (table.activeFocus ? Theme.focusRing : Theme.outline) : Theme.info
                Accessible.role: Accessible.Cell
                // The content may go before its cells when a tab closes.
                Accessible.name: pane.rows ? qsTr("%1: %2").arg(pane.rows.heading(tableCell.column)).arg(tableCell.display)
                                           : tableCell.display
                Label {
                    id: cell
                    anchors.fill: parent
                    anchors.leftMargin: Type.padding
                    anchors.rightMargin: Type.padding
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: pane.rows && pane.rows.numeric(tableCell.column) ? Text.AlignRight : Text.AlignLeft
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.textPrimary
                    text: tableCell.display
                }
                HoverHandler { id: cellHover }
                ToolTip.visible: cellHover.hovered && cell.truncated
                ToolTip.text: tableCell.display
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: function(point) {
                        table.selectionModel.setCurrentIndex(pane.rows.index(tableCell.row, tableCell.column),
                                                             ItemSelectionModel.NoUpdate)
                        contextMenu.popup(tableCell, point.position.x, point.position.y)
                    }
                }
            }
            ScrollBar.vertical: ScrollBar {
                policy: table.contentHeight > table.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            ScrollBar.horizontal: ScrollBar {
                policy: table.contentWidth > table.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
        }
    }
}
