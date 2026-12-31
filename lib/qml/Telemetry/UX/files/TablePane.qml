// The Viewer's Table mode: a CSV's rows under its headings, and the Modbus
// map's values (ModbusMapView). A heading sorts its column - ascending,
// descending, then the file's order - numbers as numbers and words in natural
// order; Filter keeps the rows containing a text; Find walks the shown cells.
// The user moves, sizes and hides the columns from the header (CO-1), kept for
// every file with the same headings; a hidden column is out of the rows,
// Filter, Find and Copy too. The first `stay` columns do not scroll sideways,
// as long as they take no more than half the view. Read-only. MIT.
//
// Rows are selected by a drag, Shift+click and Ctrl+click (a click alone only
// marks the cell) and copied with tabs. The host gives `content`, a
// FileContent; its `rows` is the model. Keys: arrows, Page Up and Down,
// Home and End (with Ctrl the first and last row; with Shift a range of rows),
// Ctrl+Space the current row, Ctrl+A all rows shown, Esc none, Ctrl+C the
// selected rows (else the cell), Ctrl+Shift+C with titles, Ctrl+F find
// (Enter / F3 next, Shift+Enter / Shift+F3 previous), Ctrl+L filter, Menu /
// Shift+F10 the menu.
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
    // Shown columns that stay at the left.
    property int stay: 1
    // ---- what a host of other rows than a CSV's says ----
    // What the file's order is called, and the arrangement the columns are
    // kept under (empty: one per set of headings).
    property string orderWord: qsTr("file order")
    property string arrangementKey: ""
    // Column ids hidden until the user shows them; each column's width in
    // characters (else as wide as its cells); shorter titles to draw.
    property var hiddenAtFirst: []
    property var columnCharacters: ({})
    property var shortTitles: ({})
    // What the selected rows come to, after their count, and why.
    property string pickedNote: ""
    property string pickedNoteTip: ""
    // What a cell says on hover, beside its own text: function(row, column).
    property var cellTip: null
    // The host's own items of the row menu, asked as it opens: a function
    // giving {section: "top", "copy" or "find", name, text, able, run, items},
    // or {section, separator: true}.
    property var menuEntries: null
    // The start of the object names, for a host's own views and checks.
    property string namePrefix: "table"
    // The text the last search was for: typing a new one waits, Enter on it does not.
    property string lastFound: ""

    function focusContent() { table.forceActiveFocus() }
    // Every row again: no filter text, nothing chosen in the funnel.
    function clearFilter() {
        filterField.text = ""
        filterLater.stop()
        if (rows) {
            rows.setFilter("")
            if (rows.clearChoices !== undefined)
                rows.clearChoices()
        }
    }
    // What the pane does for itself: not a host's.
    QtObject {
        id: own
        objectName: "tableState"
        readonly property string viewName: namePrefix === "table" ? "fileViewerTable" : namePrefix + "Rows"
        // Those that fit in half the view now; held while a column is being sized,
        // so that a column widened does not leave the part it is dragged in.
        property int stayShown: 0
        Binding on stayShown {
            value: own.fitting
            when: columnHeader.resizing < 0
            restoreMode: Binding.RestoreNone
        }
        readonly property int fitting: {
            void widthTick
            void columnLayout.revision
            const columns = table.columns
            let sum = 0, count = 0
            while (count < Math.min(stay, columns)) {
                sum += widthOf(count) + (count > 0 ? table.columnSpacing : 0)
                if (sum > body.width / 2)
                    break
                ++count
            }
            return count
        }
        // The row a range of rows starts from; -1 before any.
        property int anchorRow: -1
        property int widthTick: 0
        // How many rows are shown, or how many are selected.
        readonly property string statusWords: {
            if (!rows)
                return ""
            const picked = rows.pickedCount
            if (picked > 0) {
                const counted = picked === 1 ? qsTr("1 row selected") : qsTr("%L1 rows selected").arg(picked)
                return pane.pickedNote.length > 0 ? qsTr("%1 · %2").arg(counted).arg(pane.pickedNote) : counted
            }
            return rows.shownRows === rows.totalRows
                ? (rows.totalRows === 1 ? qsTr("1 row") : qsTr("%1 rows").arg(rows.totalRows))
                : qsTr("%1 of %2 rows").arg(rows.shownRows).arg(rows.totalRows)
        }
        // The funnel's entries and, in words, those chosen.
        readonly property var choices: rows && rows.choices !== undefined ? rows.choices : []
        readonly property string chosenWords: choices.filter(function(entry) { return entry.chosen })
            .map(function(entry) { return entry.tip }).join(", ")
        function setCurrent(row, column) {
            table.selectionModel.setCurrentIndex(rows.index(row, column), ItemSelectionModel.NoUpdate)
        }
        // ---- selected rows and their copies ----
        // The selected rows, else the row of the current cell.
        function actedRows() {
            if (rows.pickedCount > 0)
                return rows.pickedRows()
            const at = current()
            return at.valid ? [at.row] : []
        }
        function copy() {
            if (rows.pickedCount > 0)
                Clipboard.setText(rows.rowsText(rows.pickedRows(), false, "tsv"))
            else
                copyCell()
        }
        function copyWithTitles() {
            const acted = actedRows()
            if (acted.length > 0)
                Clipboard.setText(rows.rowsText(acted, true, "tsv"))
        }
        function selectAll() {
            rows.pickAll()
            anchorRow = 0
        }
        function clearSelection() {
            rows.clearPicked()
            anchorRow = -1
        }
        // A click on a cell: alone it only marks it; Shift takes the rows from
        // the last one to here; Ctrl takes one row in or out.
        function clickCell(row, column, modifiers) {
            table.forceActiveFocus()
            if (row < 0) {
                clearSelection()
                return
            }
            const at = current()
            if (modifiers & Qt.ShiftModifier) {
                if (anchorRow < 0)
                    anchorRow = at.valid ? at.row : row
                rows.holdPicked()
                rows.pickRange(anchorRow, row, (modifiers & Qt.ControlModifier) !== 0)
            } else if (modifiers & Qt.ControlModifier) {
                // The cell marked by a click before is the first of them.
                if (rows.pickedCount === 0 && at.valid && at.row !== row)
                    rows.togglePicked(at.row)
                rows.togglePicked(row)
                anchorRow = row
            } else {
                clearSelection()
                anchorRow = row
            }
            setCurrent(row, column)
        }
        // The keys' move of the current cell; with Shift, over a range of rows.
        function moveTo(row, column, range) {
            const count = rows.shownRows, columns = table.columns
            if (count === 0 || columns === 0)
                return
            const at = current()
            row = Math.max(0, Math.min(count - 1, row))
            column = Math.max(0, Math.min(columns - 1, column))
            if (range) {
                if (anchorRow < 0 || rows.pickedCount === 0)
                    anchorRow = at.valid ? at.row : row
                rows.pickRange(anchorRow, row, false)
            } else if (!at.valid || row !== at.row) {
                clearSelection()
            }
            showCell(row, column)
        }
        function keyMove(event) {
            const at = current()
            const row = at.valid ? at.row : 0, column = at.valid ? at.column : 0
            const control = (event.modifiers & Qt.ControlModifier) !== 0
            const range = (event.modifiers & Qt.ShiftModifier) !== 0
            const page = Math.max(1, Math.floor(rowsArea.height / (Type.rowHeight + table.rowSpacing)) - 1)
            switch (event.key) {
            case Qt.Key_Up: moveTo(at.valid ? row - 1 : 0, column, range); break
            case Qt.Key_Down: moveTo(at.valid ? row + 1 : 0, column, range); break
            case Qt.Key_PageUp: moveTo(row - page, column, range); break
            case Qt.Key_PageDown: moveTo(row + page, column, range); break
            case Qt.Key_Left: moveTo(row, at.valid ? column - 1 : 0, false); break
            case Qt.Key_Right: moveTo(row, at.valid ? column + 1 : 0, false); break
            case Qt.Key_Home: moveTo(control ? 0 : row, control ? column : 0, control && range); break
            case Qt.Key_End: moveTo(control ? rows.shownRows - 1 : row, control ? column : table.columns - 1, control && range); break
            default: return false
            }
            return true
        }
        // The keys the table takes before any window's shortcut.
        function takes(event) {
            const control = (event.modifiers & Qt.ControlModifier) !== 0
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0
            const alt = (event.modifiers & Qt.AltModifier) !== 0
            return (event.key === Qt.Key_C && control && !alt) || (event.key === Qt.Key_A && control && !alt && !shift)
                || (event.key === Qt.Key_Escape && !!rows && rows.pickedCount > 0)
        }
        function press(event) {
            if (!rows)
                return
            const control = (event.modifiers & Qt.ControlModifier) !== 0
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0
            if (event.key === Qt.Key_C && control && shift)
                copyWithTitles()
            else if (event.key === Qt.Key_C && control)
                copy()
            else if (event.key === Qt.Key_A && control && !shift)
                selectAll()
            else if (event.key === Qt.Key_Escape && rows.pickedCount > 0)
                clearSelection()
            else if (event.key === Qt.Key_Space && control) {
                const at = current()
                if (at.valid) {
                    rows.togglePicked(at.row)
                    anchorRow = at.row
                }
            } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && shift)) {
                const at = current()
                const cell = at.valid ? cellItem(at.row, at.column) : null
                openMenu(cell ? cell : table, 16, cell ? cell.height : 16)
            } else if (!keyMove(event))
                return
            event.accepted = true
        }
        function cellItem(row, column) {
            return (column < stayShown ? fixed : table).itemAtCell(Qt.point(column, row))
        }
        // The host's items in the menu, made anew each time it opens.
        property var added: []
        function place(menu) {
            for (let i = added.length - 1; i >= 0; --i) {
                if (added[i] instanceof Menu)
                    contextMenu.removeMenu(added[i])
                else
                    contextMenu.removeItem(added[i])
            }
            added = []
            const entries = pane.menuEntries ? pane.menuEntries() : []
            const indexOf = function(name) {
                for (let i = 0; i < contextMenu.count; ++i)
                    if (contextMenu.itemAt(i).objectName === name)
                        return i
                return contextMenu.count
            }
            const next = {top: 0}
            for (const entry of entries) {
                const section = entry.section
                if (next[section] === undefined)
                    next[section] = section === "copy" ? indexOf("tableCopyTitles") + 1 : indexOf("tableFilterRows") + 1
                const at = next[section]
                if (entry.separator) {
                    const line = entrySeparator.createObject(contextMenu.contentItem)
                    contextMenu.insertItem(at, line)
                    added.push(line)
                } else if (entry.items) {
                    const sub = entryMenu.createObject(contextMenu, {title: entry.text, objectName: entry.name})
                    // Made in the submenu: an item made in this menu's list is
                    // laid out there as a row of its own until the submenu opens
                    // (MV-3).
                    for (const item of entry.items)
                        sub.addItem(entryItem.createObject(sub.contentItem, {entry: item}))
                    contextMenu.insertMenu(at, sub)
                    added.push(sub)
                } else {
                    const item = entryItem.createObject(contextMenu.contentItem, {entry: entry})
                    contextMenu.insertItem(at, item)
                    added.push(item)
                }
                next[section] = at + 1
                // What stands below moves down with every one put above it.
                for (const other in next)
                    if (other !== section && next[other] >= at)
                        ++next[other]
            }
        }
        function openMenu(item, x, y) {
            place()
            // Wide enough for its longest item: a reason in brackets and a
            // shortcut are not cut.
            let widest = 0
            for (let i = 0; i < contextMenu.count; ++i)
                widest = Math.max(widest, contextMenu.itemAt(i) ? contextMenu.itemAt(i).implicitWidth : 0)
            contextMenu.width = Math.max(contextMenu.implicitWidth,
                                         widest + contextMenu.leftPadding + contextMenu.rightPadding)
            contextMenu.openAt(item, x, y)
        }
        // ---- the pointer over the rows ----
        // The row and the column at a place in rowsArea; a row outside the file
        // is -1, or with `within` the nearest one.
        function rowAt(y, within) {
            const row = Math.floor((table.contentY - table.originY + y) / (Type.rowHeight + table.rowSpacing))
            const count = rows ? rows.shownRows : 0
            return within ? Math.max(0, Math.min(count - 1, row)) : row >= 0 && row < count ? row : -1
        }
        function columnAt(x) {
            const left = x < table.x
            let at = left ? x : x - table.x + table.contentX - table.originX
            const last = left ? stayShown : table.columns
            for (let column = left ? 0 : stayShown; column < last; ++column) {
                at -= widthOf(column) + table.columnSpacing
                if (at < 0)
                    return column
            }
            return Math.max(0, last - 1)
        }
        function dragTo(x, y) {
            const row = rowAt(y, true)
            if (row < 0 || anchorRow < 0)
                return
            rows.pickRange(anchorRow, row, true)
            setCurrent(row, columnAt(x))
        }
        // The widest cell of each column, by its id, since these rows are shown.
        property var widest: ({})
        function forget() { widest = ({}) }
        // A column's cells as laid out so far, in whichever part has it. Never
        // narrower again: a bar that hides the widest row would make the
        // column fit, go, and bring the row back, without an end.
        function measured(column) {
            const id = idAt(column)
            const cells = Math.max(table.implicitColumnWidth(column), fixed.implicitColumnWidth(column), widest[id] || 0)
            widest[id] = cells
            return cells
        }
        function widthOf(column) {
            const cells = measured(column)
            // The user's width, never under a number column's widest number.
            const user = userWidth(idAt(column))
            if (user > 0)
                return Math.max(user, rows && rows.numeric(column) ? cells : 0, 24)
            const heading = rows ? headingMetrics.advanceWidth(titleOf(rows.heading(column))) + 40 : 0
            // A column of known width is never measured by its rows.
            const characters = columnCharacters[idAt(column)]
            if (characters > 0)
                return Math.ceil(Math.max(characters * fixedMetrics.averageCharacterWidth + Type.groupSpacing, heading))
            return Math.min(420, Math.max(cells, heading, 72))
        }
        // Whether the columns that scroll need more than this width.
        function wider(room) {
            void widthTick
            void columnLayout.revision
            let left = room + table.columnSpacing
            for (let column = stayShown; column < table.columns && left >= 0; ++column)
                left -= widthOf(column) + table.columnSpacing
            return left < 0
        }
        function relayout() {
            if (table && fixed) {
                table.forceLayout()
                fixed.forceLayout()
            }
        }
        function titleOf(id) { return shortTitles[id] || id }
        onStayShownChanged: relayoutLater.restart()
        // A selection is news for a screen reader.
        onStatusWordsChanged: if (visible && rows && rows.pickedCount > 0) pane.Accessible.announce(statusWords)
    }

    // A heading is never cut: a column is as wide as its widest cell or its heading.
    FontMetrics {
        id: fixedMetrics
        font.family: Type.fixedFamily
    }
    FontMetrics {
        id: headingMetrics
        font.weight: Type.headingWeight
    }
    function current() { return table.selectionModel.currentIndex }
    function showCell(row, column) {
        if (row < 0)
            return
        own.setCurrent(row, column)
        // A column that stays is in view sideways; only the row may not be.
        if (column < own.stayShown)
            table.positionViewAtRow(row, TableView.Contain)
        else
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
        objectName: pane.namePrefix + "ColumnLayout"
        key: pane.arrangementKey.length > 0 ? pane.arrangementKey
             : pane.columnIds.length > 0 ? "viewer.table." + Qt.md5(pane.columnIds.join("\u001f")).slice(0, 12) : ""
        // Any column may be hidden but the file's first.
        columns: pane.columnIds.map(function(id, i) {
            return {id: id, title: id, kind: pane.fileColumns[i].numeric ? "number" : "text", optional: i > 0,
                    shown: pane.hiddenAtFirst.indexOf(id) < 0}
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
            if (at >= 0 && columnLayout.shownWhen(id, hiddenAtFirst.indexOf(id) < 0))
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
    // The columns' widths once more. Not Qt.callLater either: a tab of a Repeater that
    // is closed is without its context for a moment before it goes, and the call came
    // in that moment.
    Timer {
        id: relayoutLater
        interval: 0
        onTriggered: own.relayout()
    }
    Connections {
        target: columnLayout
        function onChanged() { arrangeLater.restart() }
    }
    onRowsChanged: own.forget()
    Connections {
        target: pane.rows
        ignoreUnknownSignals: true
        function onModelReset() { own.forget() }
        // Another filter: other rows.
        function onShownChanged() { own.forget() }
    }
    onColumnIdsChanged: arrangeLater.restart()
    function applyArranged() {
        applyOrder()
        own.relayout()
    }
    // Every column in the user's order, as arranged now: {id, shown, width}.
    readonly property var arranged: {
        void columnLayout.revision
        return columnLayout.order.filter(function(id) { return columnIds.indexOf(id) >= 0 }).map(function(id) {
            const user = userWidth(id)
            return {id: id, shown: columnLayout.shownWhen(id, hiddenAtFirst.indexOf(id) < 0),
                    width: user > 0 ? Math.max(user, Type.groupSpacing * 2)
                                    : Math.ceil((columnCharacters[id] || 12) * fixedMetrics.averageCharacterWidth)
                                      + Type.groupSpacing}
        })
    }
    // The id of the column shown at column.
    function idAt(column) {
        const file = rows && typeof rows.fileColumn === "function" ? rows.fileColumn(column) : column
        return file >= 0 && file < columnIds.length ? columnIds[file] : ""
    }
    // A width the user gave, in pixels at this zoom, or 0.
    function userWidth(id) {
        const ems = id.length > 0 ? columnLayout.widthEms(id) : -1
        return ems > 0 ? Math.min(ems * Type.bodyPixels, Math.max(420, body.width * 0.6)) : 0
    }
    // The header's columns as laid out now, left to right, in the gestures'
    // pixels; column is where each is shown in the model. Every column, in
    // view or not, so that none comes or goes while one is being sized: the
    // ones that stay from their widths, the others from the first title in
    // view.
    property int cellsTick: 0
    readonly property var columnCells: {
        void cellsTick
        void columnLayout.revision
        void own.widthTick
        const out = []
        if (!rows || table.columns === 0)
            return out
        const count = table.columns, gap = table.columnSpacing
        const widths = []
        for (let column = 0; column < count; ++column)
            widths.push(own.widthOf(column))
        const stays = own.stayShown
        const first = Math.max(stays, header.leftColumn)
        const item = first < count ? header.itemAtCell(Qt.point(first, 0)) : null
        // Where the column `first` begins.
        let x = item ? item.mapToItem(columnHeader, 0, 0).x : table.x - (table.contentX - table.originX)
        for (let column = item ? first - 1 : -1; column >= stays; --column)
            x -= widths[column] + gap
        const add = function(column, at) {
            const id = idAt(column)
            // A number column never under its widest cell, no column under
            // its heading.
            const heading = Math.ceil(headingMetrics.advanceWidth(own.titleOf(rows.heading(column)))) + 28
            const cells = rows.numeric(column) ? own.measured(column) : 0
            out.push({id: id, column: column, x: at, width: widths[column], title: id, label: own.titleOf(id),
                      movable: true, resizable: true,
                      min: Math.max(24, heading, cells), max: Math.max(420, body.width * 0.6)})
        }
        let left = 0
        for (let column = 0; column < stays; ++column) {
            add(column, left)
            left += widths[column] + gap
        }
        for (let column = stays; column < count; ++column) {
            // Not those scrolled away under the columns that stay.
            if (x + widths[column] > table.x)
                add(column, x)
            x += widths[column] + gap
        }
        return out
    }

    Component {
        id: entryItem
        MenuItem {
            property var entry
            objectName: entry.name || ""
            text: entry.text
            enabled: entry.able !== false
            onTriggered: entry.run()
        }
    }
    Component {
        id: entryMenu
        Menu {}
    }
    Component {
        id: entrySeparator
        RowMenuSeparator {}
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
    RowMenu {
        id: contextMenu
        objectName: pane.namePrefix + "Menu"
        letters: true
        RowMenuItem {
            objectName: "tableCopy"
            readonly property int picked: pane.rows ? pane.rows.pickedCount : 0
            text: picked > 1 ? qsTr("&Copy %L1 rows\tCtrl+C").arg(picked)
                : picked === 1 ? qsTr("&Copy 1 row\tCtrl+C") : qsTr("&Copy cell\tCtrl+C")
            able: picked > 0 || pane.current().valid
            onTriggered: own.copy()
        }
        RowMenuItem {
            objectName: "tableCopyTitles"
            text: qsTr("Copy with &titles\tCtrl+Shift+C")
            able: !!pane.rows && (pane.rows.pickedCount > 0 || pane.current().valid)
            onTriggered: own.copyWithTitles()
        }
        Menu {
            title: filterField.text.length > 0 ? qsTr("Copy shown rows a&s") : qsTr("Copy a&ll as")
            MenuItem { text: qsTr("&CSV"); onTriggered: Clipboard.setText(pane.rows.shownText("csv")) }
            MenuItem { text: qsTr("&TSV (for a spreadsheet)"); onTriggered: Clipboard.setText(pane.rows.shownText("tsv")) }
        }
        RowMenuSeparator {}
        MenuItem {
            text: qsTr("&Find…\tCtrl+F")
            onTriggered: findBar.open()
        }
        MenuItem {
            objectName: "tableFilterRows"
            text: qsTr("F&ilter rows…\tCtrl+L")
            onTriggered: {
                filterField.forceActiveFocus()
                filterField.selectAll()
            }
        }
        RowMenuSeparator {}
        MenuItem {
            objectName: "tableSortAscending"
            readonly property int column: pane.current().valid ? pane.current().column : -1
            // No rows once the file is closed, which it can be while the menu is open.
            text: column < 0 || !pane.rows ? qsTr("Sort &ascending") : qsTr("Sort &ascending by %1").arg(pane.rows.heading(column))
            enabled: column >= 0
            checkable: true
            checked: column >= 0 && !!pane.rows && pane.rows.sortedColumn === column && !pane.rows.descending
            onTriggered: pane.rows.sortColumn(column, false)
        }
        MenuItem {
            objectName: "tableSortDescending"
            readonly property int column: pane.current().valid ? pane.current().column : -1
            text: column < 0 || !pane.rows ? qsTr("Sort &descending") : qsTr("Sort &descending by %1").arg(pane.rows.heading(column))
            enabled: column >= 0
            checkable: true
            checked: column >= 0 && !!pane.rows && pane.rows.sortedColumn === column && pane.rows.descending
            onTriggered: pane.rows.sortColumn(column, true)
        }
        MenuItem {
            objectName: "tableClearSort"
            text: pane.orderWord === qsTr("file order") ? qsTr("Clear sort (file &order)")
                                                        : qsTr("Back to %1").arg(pane.orderWord)
            enabled: pane.rows && pane.rows.sortedColumn >= 0
            onTriggered: pane.rows.clearSort()
        }
        onClosed: table.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Filter: only the rows with this text in some cell. Then how many
        // rows, or what is selected; on a line of its own where it does not fit.
        GridLayout {
            id: filterRow
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            columnSpacing: Type.padding
            rowSpacing: Type.tight
            readonly property bool narrow: width < 560 * Type.bodyPixels / 13
            columns: narrow ? 1 : 2
            RowLayout {
                Layout.fillWidth: true
                Layout.maximumWidth: filterRow.narrow ? Number.POSITIVE_INFINITY : 360
                spacing: Type.padding
                Label {
                    visible: !filterRow.narrow
                    text: qsTr("Filter")
                    color: Theme.textSecondary
                }
                TextField {
                    id: filterField
                    objectName: pane.namePrefix + "Filter"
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
                    objectName: pane.namePrefix + "FilterClear"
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
                // The funnel, as the Device tree's: nothing chosen shows all.
                IconToolButton {
                    id: funnel
                    objectName: pane.namePrefix + "Funnel"
                    visible: own.choices.length > 0
                    iconName: "filter"
                    switchedOn: own.chosenWords.length > 0
                    text: switchedOn ? qsTr("Shown: %1").arg(own.chosenWords) : qsTr("Show only some rows")
                    onClicked: funnelMenu.open()
                    Accessible.role: Accessible.ButtonMenu
                    Menu {
                        id: funnelMenu
                        objectName: pane.namePrefix + "FunnelMenu"
                        y: funnel.height
                        Repeater {
                            model: own.choices.filter(function(entry) { return entry.group === 0 })
                            KindsMenuItem {
                                required property var modelData
                                objectName: pane.namePrefix + "Choice_" + modelData.group + "_" + modelData.value
                                word: modelData.word
                                total: modelData.count
                                checked: modelData.chosen
                                onTriggered: pane.rows.toggleChoice(modelData.group, modelData.value)
                            }
                        }
                        MenuSeparator {}
                        Repeater {
                            model: own.choices.filter(function(entry) { return entry.group === 1 })
                            KindsMenuItem {
                                required property var modelData
                                objectName: pane.namePrefix + "Choice_" + modelData.group + "_" + modelData.value
                                word: modelData.word
                                total: modelData.count
                                checked: modelData.chosen
                                onTriggered: pane.rows.toggleChoice(modelData.group, modelData.value)
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            objectName: pane.namePrefix + "ChoicesAll"
                            text: qsTr("Show all")
                            enabled: own.chosenWords.length > 0
                            onTriggered: pane.rows.clearChoices()
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Type.padding
                Label {
                    id: countLabel
                    objectName: pane.namePrefix + "Shown"
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.pointSize: Type.caption
                    text: own.statusWords
                    HoverHandler { id: countHover }
                    readonly property bool noted: pane.pickedNoteTip.length > 0 && !!pane.rows && pane.rows.pickedCount > 0
                    ToolTip.visible: countHover.hovered && (countLabel.truncated || noted)
                    ToolTip.text: noted ? qsTr("%1\n%2").arg(own.statusWords).arg(pane.pickedNoteTip) : own.statusWords
                }
                Label {
                    objectName: pane.namePrefix + "SortedBy"
                    visible: sortedBack.visible
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.pointSize: Type.caption
                    text: visible ? qsTr("sorted by %1").arg(pane.rows.heading(pane.rows.sortedColumn)) : ""
                }
                LinkButton {
                    id: sortedBack
                    objectName: pane.namePrefix + "SortedBack"
                    visible: !!pane.rows && pane.rows.sortedColumn >= 0
                    tint: Theme.textSecondary
                    font.pointSize: Type.caption
                    text: qsTr("Back to %1").arg(pane.orderWord)
                    onClicked: {
                        pane.rows.clearSort()
                        table.forceActiveFocus()
                    }
                }
                Item { Layout.fillWidth: true }
            }
        }

        FindBar {
            id: findBar
            objectName: pane.namePrefix + "Find"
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
        // over them the gestures that arrange the columns (CO-1). The columns
        // that stay have their own header, as they have their own rows.
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(header.implicitHeight, Type.rowHeight)
            z: 1 // the resize guide lies over the rows
            HorizontalHeaderView {
                id: fixedHeader
                objectName: "fileViewerTableStayHeader"
                width: fixed.width
                height: parent.height
                visible: own.stayShown > 0
                syncView: fixed
                clip: true
                onLayoutChanged: pane.cellsTick++
                delegate: headingDelegate
            }
            HorizontalHeaderView {
                id: header
                objectName: "fileViewerTableHeader"
                x: table.x
                width: table.width
                height: parent.height
                syncView: table
                clip: true
                // The header's cells moved: the gestures' columns follow them.
                onContentXChanged: pane.cellsTick++
                onLayoutChanged: pane.cellsTick++
                delegate: headingDelegate
            }
            // Drag a gap to size a column, a title to move it, right-click for
            // the columns and Reset; one Tab stop. Enter on a title sorts by it,
            // as a click does.
            // Clipped to the header and the rows: a column out of view takes
            // no clicks, and the resize guide runs down over the rows.
            Item {
                width: rowsArea.width
                height: parent.height + rowsArea.height
                clip: true
                ColumnHeader {
                    id: columnHeader
                    objectName: pane.namePrefix + "ColumnHeader"
                    width: rowsArea.width
                    height: parent.parent.height
                    layout: columnLayout
                    cells: pane.columnCells
                    gap: table.columnSpacing
                    scrolls: true
                    guideHeight: rowsArea.height
                    onActivated: function(id) {
                        const cell = pane.columnCells.find(function(c) { return c.id === id })
                        if (cell)
                            pane.rows.sortBy(cell.column)
                    }
                    onLeave: table.forceActiveFocus()
                }
            }
        }

        // The rows in two parts, the columns that stay and the others, and the
        // bars beside them, not over them.
        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            readonly property real fixedWidth: {
                void own.widthTick
                void columnLayout.revision
                let sum = 0
                for (let column = 0; column < own.stayShown; ++column)
                    sum += own.widthOf(column) + (column > 0 ? table.columnSpacing : 0)
                return Math.ceil(sum)
            }
            readonly property real scrollingX: own.stayShown > 0 ? fixedWidth + 1 : 0
            readonly property real rowsHeight: table.rows * (Type.rowHeight + table.rowSpacing)
            // A bar takes room, which may call for the other one.
            // From the columns' own widths: the view's contentWidth follows what
            // it has laid out, which follows the bars, and that has no end.
            readonly property bool needVertical: rowsHeight - table.rowSpacing
                > height - (own.wider(width - scrollingX) ? across.implicitHeight : 0)
            readonly property bool needHorizontal: own.wider(width - scrollingX - (needVertical ? down.implicitWidth : 0))

            Item {
                id: rowsArea
                width: body.width - (body.needVertical ? down.implicitWidth : 0)
                height: body.height - (body.needHorizontal ? across.implicitHeight : 0)

                TableView {
                    id: fixed
                    objectName: own.viewName + "Stay"
                    width: body.fixedWidth
                    height: parent.height
                    visible: own.stayShown > 0
                    clip: true
                    syncView: table
                    syncDirection: Qt.Vertical
                    columnSpacing: table.columnSpacing
                    rowSpacing: table.rowSpacing
                    boundsBehavior: Flickable.StopAtBounds
                    acceptedButtons: Qt.NoButton
                    model: table.model
                    selectionModel: table.selectionModel
                    keyNavigationEnabled: false
                    columnWidthProvider: function(column) { return column < own.stayShown ? own.widthOf(column) : 0 }
                    onLayoutChanged: own.widthTick++
                    delegate: cellDelegate
                }
                Rectangle {
                    objectName: "fileViewerTableEdge"
                    visible: own.stayShown > 0
                    x: body.fixedWidth
                    width: 1
                    height: Math.min(parent.height, body.rowsHeight)
                    // Stronger while something is scrolled under it.
                    color: table.contentX - table.originX > 0.5 ? Theme.outline : Theme.outlineVariant
                    Accessible.ignored: true
                }
                TableView {
                    id: table
                    // A zoom changes the row height: the rows already laid out follow it.
                    Connections {
                        target: Type
                        function onRowHeightChanged() {
                            own.forget()
                            relayoutLater.restart()
                        }
                    }
                    objectName: own.viewName
                    Accessible.role: Accessible.Table
                    Accessible.name: pane.Accessible.name.length > 0 ? pane.Accessible.name : qsTr("Table")
                    x: body.scrollingX
                    width: parent.width - x
                    height: parent.height
                    clip: true
                    columnSpacing: 1
                    rowSpacing: 1
                    boundsBehavior: Flickable.StopAtBounds
                    // The mouse selects; a finger still scrolls.
                    acceptedButtons: Qt.NoButton
                    activeFocusOnTab: true
                    focus: true
                    keyNavigationEnabled: false
                    selectionModel: ItemSelectionModel { model: table.model }
                    // Tab leaves the view and the arrows move within it, as in any
                    // grid; TableView itself would step through every cell first (S4-E).
                    // Ctrl+Tab goes on to who has it.
                    Keys.onTabPressed: event => leave(event, true)
                    Keys.onBacktabPressed: event => leave(event, false)
                    function leave(event, forward) {
                        event.accepted = !(event.modifiers & Qt.ControlModifier)
                        if (event.accepted)
                            table.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
                    }
                    Keys.onShortcutOverride: function(event) { event.accepted = own.takes(event) }
                    Keys.onPressed: function(event) { own.press(event) }
                    // Only while the table is shown: a hidden tab keeps no cells.
                    model: pane.visible ? pane.rows : null
                    columnWidthProvider: function(column) { return column < own.stayShown ? 0 : own.widthOf(column) }
                    onLayoutChanged: own.widthTick++
                    delegate: cellDelegate
                    ScrollBar.vertical: ScrollBar {
                        id: down
                        objectName: "fileViewerTableVerticalBar"
                        parent: body
                        x: rowsArea.width
                        height: rowsArea.height
                        policy: body.needVertical ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                    ScrollBar.horizontal: ScrollBar {
                        id: across
                        objectName: "fileViewerTableHorizontalBar"
                        parent: body
                        x: table.x
                        y: rowsArea.height
                        width: table.width
                        policy: body.needHorizontal ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                }

                // A press marks the cell; a mouse drag selects the rows it passes.
                TapHandler {
                    id: pressed_
                    objectName: "fileViewerTablePress"
                    acceptedButtons: Qt.LeftButton
                    onPressedChanged: {
                        if (!pressed || point.device.type === PointerDevice.TouchScreen)
                            return
                        const at = point.position
                        own.clickCell(own.rowAt(at.y, false), own.columnAt(at.x), point.modifiers)
                    }
                    onTapped: function(point) {
                        if (point.device.type === PointerDevice.TouchScreen)
                            own.clickCell(own.rowAt(point.position.y, false), own.columnAt(point.position.x), Qt.NoModifier)
                    }
                }
                DragHandler {
                    id: sweep
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: Qt.KeyboardModifierMask
                    dragThreshold: 4
                    // Never from an item: a window's button over this row keeps its press.
                    grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
                    onActiveChanged: {
                        if (!active)
                            return
                        const at = centroid.pressPosition
                        const row = own.rowAt(at.y, false)
                        if (row < 0) {
                            own.anchorRow = -1
                            return
                        }
                        if (own.anchorRow < 0)
                            own.anchorRow = row
                        // What Ctrl or Shift kept stays; the drag adds to it.
                        pane.rows.holdPicked()
                    }
                    onCentroidChanged: if (active) own.dragTo(centroid.position.x, centroid.position.y)
                }
                // Past the top or bottom edge the rows scroll on, the faster
                // the farther.
                Timer {
                    interval: 30
                    repeat: true
                    readonly property real over: !sweep.active ? 0
                        : sweep.centroid.position.y < 0 ? sweep.centroid.position.y
                        : Math.max(0, sweep.centroid.position.y - rowsArea.height)
                    running: over !== 0
                    onTriggered: {
                        const step = Math.sign(over) * Math.min(rowsArea.height, Math.max(Type.rowHeight / 2, Math.abs(over)))
                        table.contentY = Math.max(table.originY, Math.min(table.originY + table.contentHeight - table.height,
                                                                          table.contentY + step))
                        own.dragTo(sweep.centroid.position.x, sweep.centroid.position.y)
                    }
                }
            }
        }
    }

    Component {
        id: headingDelegate
        Rectangle {
            id: heading
            required property int column
            required property string display
            readonly property bool sorted: pane.rows && pane.rows.sortedColumn === column
            readonly property bool numeric: pane.rows && pane.rows.numeric(column)
            objectName: pane.namePrefix + "Title_" + pane.idAt(column)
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
                text: own.titleOf(heading.display)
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
                        : qsTr("Back to %1").arg(pane.orderWord)
        }
    }

    Component {
        id: cellDelegate
        Rectangle {
            id: tableCell
            required property string display
            required property int row
            required property int column
            required property bool current
            readonly property bool picked: !!pane.rows && pane.rows.pickedRevision >= 0 && pane.rows.isPicked(row)
            readonly property bool currentRow: table.selectionModel.currentIndex.row === row
            readonly property string kind: pane.rows ? pane.rows.kind(column) : ""
            objectName: pane.namePrefix + "Cell_" + pane.idAt(column)
            // A cell Find would land on, while Find is open.
            readonly property bool match: findBar.visible && findBar.text.length > 0 &&
                                          display.toLowerCase().indexOf(findBar.text.toLowerCase()) >= 0
            implicitWidth: Math.min(360, Math.max(72, cell.implicitWidth + 16))
            implicitHeight: Type.rowHeight
            color: picked ? Theme.stateSelected : match ? Theme.infoContainer
                 : row % 2 ? Theme.surfaceAlternate : Theme.surface
            border.width: current ? 2 : match ? 1 : 0
            border.color: current ? (table.activeFocus ? Theme.focusRing : Theme.outline) : Theme.info
            Accessible.role: Accessible.Cell
            Accessible.selectable: true
            Accessible.selected: picked
            // The content may go before its cells when a tab closes.
            Accessible.name: pane.rows ? qsTr("%1: %2").arg(pane.rows.heading(tableCell.column)).arg(tableCell.display)
                                       : tableCell.display
            // The row of the current cell, quietly.
            Rectangle {
                anchors.fill: parent
                visible: tableCell.currentRow && !tableCell.picked
                color: Theme.stateHover
                border.width: 0
            }
            Label {
                id: cell
                anchors.fill: parent
                anchors.leftMargin: Type.padding
                anchors.rightMargin: Type.padding
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: pane.rows && pane.rows.numeric(tableCell.column) ? Text.AlignRight : Text.AlignLeft
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: tableCell.picked ? Theme.selectedForeground : Theme.textPrimary
                text: tableCell.display
                font.family: tableCell.kind === "hex" || tableCell.kind === "code" ? Type.fixedFamily : Qt.application.font.family
            }
            readonly property string tip: cellHover.hovered && pane.cellTip ? pane.cellTip(row, column) : ""
            HoverHandler { id: cellHover }
            ToolTip.visible: cellHover.hovered && (cell.truncated || tip.length > 0)
            ToolTip.text: tip.length > 0 ? tip : tableCell.display
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: function(point) {
                    // A right click on a selected row keeps the selection.
                    if (!tableCell.picked)
                        own.clearSelection()
                    table.forceActiveFocus()
                    own.setCurrent(tableCell.row, tableCell.column)
                    own.openMenu(tableCell, point.position.x, point.position.y)
                }
            }
        }
    }
}
