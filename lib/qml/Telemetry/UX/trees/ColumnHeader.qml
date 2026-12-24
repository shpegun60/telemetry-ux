// The gestures of a header row (CO-1, CO-2; the client's
// doc/COLUMNS_IN_EVERY_VIEW.md), over the titles a panel draws itself: a line
// stands between two titles; drag it and it stays under the pointer until a
// column reaches its least, double-click it to give a column back to the
// panel. Where the columns fill the panel the two columns beside the line share
// the room; where the table scrolls (scrolls) the column left of the line
// changes and the ones after it move. All the arithmetic of sizing is here,
// from what each cell says of itself (CO-2). Drag a title to move its column
// (Esc puts it back), right-click for
// the header menu - the optional columns, Fit, Move, Reset Columns. One Tab
// stop for the keys: Left and Right go from title to title, Ctrl+Shift+Left
// and Right move the column, Alt+Left and Right size it by an em (Alt+Shift
// by four), Shift+F10 opens the menu, Enter activates the title, Esc goes
// back to the rows. The panel gives its columns as it laid them out and
// reads the user's changes from its ColumnArrangement. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: header
    objectName: "columnHeader"

    // The panel's ColumnArrangement.
    required property var layout
    // The columns as the panel laid them out, left to right: [{id, x, width,
    // title, movable, resizable}], x and width in this item's pixels. For
    // sizing a cell may also say: min and max, the least and most width it may
    // be shown at (never under its title); flex, it takes what the others
    // leave and keeps no width of its own; fixed, a glyph that keeps its own
    // width while a column beside it can take the change; pad, the pixels of
    // width that are not the stored width; label, the title as drawn when
    // shorter than title.
    property var cells: []
    // The gap between two columns: a divider sits in its middle.
    property real gap: Type.columnGap
    // How far down the resize guide runs below the header: the rows' height.
    property real guideHeight: 0
    // What the panel shows by itself, by id, for the menu's checks.
    property var automatic: ({})
    // Columns hung from the right edge (the Device tree's): a line belongs to
    // the column on its right, for its name and its double-click.
    property bool fromRight: false
    // The table is wider than its view and scrolls: a line sizes the column on
    // its left only, and the last column has one too.
    property bool scrolls: false
    // The free pixels after the last column, which the columns left of a line
    // may take once the one right of it is at its least.
    property real spare: 0
    // Items of the panel's own for the menu's top, after the layout's
    // optional columns: [{id, title, shown}] - the Watchlist's Min, Max, ...
    property var extraItems: []

    // Esc: the keys go back to the rows.
    signal leave()
    // Enter on a title, or a click the panel handles itself (a sort).
    signal activated(string id)
    // One of extraItems chosen in the menu.
    signal extraToggled(string id)

    // The guide crosses the panel's rule under the titles too.
    z: 1
    activeFocusOnTab: true
    Accessible.role: Accessible.ColumnHeader
    Accessible.name: focusCell ? focusCell.title : qsTr("Columns")
    Accessible.description: focusCell
        ? qsTr("Column %1 of %2, %3 characters wide. Ctrl+Shift+Left or Right moves it; Alt+Left or Right resizes it; Shift+F10 for more.")
              .arg(focusIndex + 1).arg(cells.length).arg(Math.round(focusCell.width / Type.bodyPixels * 2))
        : ""

    // ---- where the pointer is ----
    function edgeOf(cell) { return cell.x + cell.width + gap / 2 }
    // The column under x, or -1.
    function cellAt(x) {
        for (let i = 0; i < cells.length; ++i)
            if (x >= cells[i].x - gap / 2 && x < edgeOf(cells[i]))
                return i
        return -1
    }
    function indexOfId(id) {
        for (let i = 0; i < cells.length; ++i)
            if (cells[i].id === id)
                return i
        return -1
    }
    function say(words) {
        header.Accessible.announce(words)
    }

    // ---- sizing (CO-2) ----
    // The lines: between every two columns, and after the last where it scrolls.
    readonly property int lineCount: Math.max(0, cells.length - (scrolls ? 0 : 1))
    function lineOf(k) {
        const cell = cells[k]
        if (!cell)
            return 0
        const end = cell.x + cell.width
        return k + 1 < cells.length ? (end + cells[k + 1].x) / 2 : end + gap / 2
    }
    // The column a line is named after, whose double-click fits it.
    function ownerOf(k) { return fromRight && k + 1 < cells.length ? cells[k + 1] : cells[k] }
    function sizable(cell) { return !!cell && (cell.resizable === true || cell.flex === true) }
    // The column that grows on a side of a line: the nearest one there, a
    // fixed glyph riding along while another column beyond it can take it.
    function sideOf(from, step) {
        for (let i = from; i >= 0 && i < cells.length; i += step)
            if (sizable(cells[i]) && !cells[i].fixed)
                return cells[i]
        return sizable(cells[from]) ? cells[from] : null
    }
    // The column that gives on a side of a line: the nearest one, or, where
    // that one is already at its least when the line is taken, the next one
    // beyond that still has room - the ones between ride along - so that no
    // line is dead while something on its side can give.
    function giverOf(from, step) {
        for (let i = from; i >= 0 && i < cells.length; i += step)
            if (sizable(cells[i]) && !cells[i].fixed && roomToShrink(cells[i]) > 0.5)
                return cells[i]
        return sideOf(from, step)
    }
    FontMetrics { id: titleMetrics; font.pointSize: Type.caption }
    function leastOf(cell) {
        const title = cell.label !== undefined ? cell.label : cell.title
        return Math.max(cell.min || 0, title.length > 0 ? Math.ceil(titleMetrics.advanceWidth(title)) : 0)
    }
    // How far a column can shrink and grow from the width it has now: never a
    // jump, so a column already past a limit has no room that way.
    function roomToShrink(cell) { return Math.max(0, cell.width - leastOf(cell)) }
    function roomToGrow(cell) { return cell.max > 0 ? Math.max(0, cell.max - cell.width) : 100000 }
    function setStored(cell, width) {
        layout.setWidthEms(cell.id, Math.max(1, width - (cell.pad || 0)) / Type.bodyPixels)
    }
    // What a press on a line holds while it is down.
    property int resizing: -1
    property var grip: null
    function takeLine(k, x) {
        const left = scrolls ? cells[k] : sideOf(k, -1)
        const right = scrolls ? null : sideOf(k + 1, 1)
        const leftGives = scrolls ? left : giverOf(k, -1), rightGives = scrolls ? null : giverOf(k + 1, 1)
        if (!scrolls && (!left || !right))
            return
        resizing = k
        grip = {pressX: x, spare: spare, left: left, right: right, leftGives: leftGives, rightGives: rightGives,
                state: layout.state(), moved: false,
                widths: cells.map(function(cell) { return {id: cell.id, width: cell.width} })}
    }
    // The line, dx from where it was taken, as far as the two columns let it.
    function dragLine(x) {
        if (resizing < 0 || !grip)
            return
        let dx = x - grip.pressX
        if (scrolls) {
            dx = Math.max(-roomToShrink(grip.left), Math.min(roomToGrow(grip.left), dx))
        } else {
            const least = -Math.min(roomToShrink(grip.leftGives), grip.right.flex ? 100000 : roomToGrow(grip.right))
            const most = Math.min(grip.left.flex ? 100000 : roomToGrow(grip.left), roomToShrink(grip.rightGives) + grip.spare)
            dx = Math.max(least, Math.min(most, dx))
        }
        if (dx === 0 && !grip.moved)
            return
        grip.moved = true
        // The side the line goes away from grows, the other gives.
        const grows = scrolls || dx > 0 ? grip.left : grip.right
        const gives = scrolls ? null : dx > 0 ? grip.rightGives : grip.leftGives
        const writes = []
        // The one that shrinks first, so no limit of the panel's is met on the way.
        if (gives && !gives.flex)
            writes.push({cell: gives, width: gives.width - Math.min(Math.abs(dx), roomToShrink(gives))})
        if (!grows.flex)
            writes.push({cell: grows, width: grows.width + (scrolls ? dx : Math.abs(dx))})
        // A column that grew or gave on the way, and takes no part now, is back.
        for (const cell of [grip.left, grip.right, grip.leftGives, grip.rightGives])
            if (cell && !cell.flex && cell !== grows && cell !== gives)
                writes.unshift({cell: cell, width: cell.width})
        for (const write of writes) {
            const now = cells[indexOfId(write.cell.id)]
            if (!now || Math.abs(now.width - write.width) > 0.1)
                setStored(write.cell, write.width)
        }
        holdOthers(grows, gives)
    }
    // A column the panel sizes by itself from the others' widths is held where
    // it was, so that nothing but the two beside the line moves.
    function holdOthers(grows, gives) {
        if (scrolls)
            return
        for (const was of grip.widths) {
            if (was.id === grows.id || (gives && was.id === gives.id))
                continue
            const cell = cells[indexOfId(was.id)]
            if (cell && cell.resizable && !cell.flex && Math.abs(cell.width - was.width) > 0.5)
                setStored(cell, was.width)
        }
    }
    function dropLine() {
        resizing = -1
        grip = null
    }
    // Esc: the widths as they were at the press.
    function cancelLine() {
        if (resizing < 0)
            return
        if (grip.moved)
            layout.restore(grip.state)
        dropLine()
    }
    function sizeBy(index, ems) {
        const cell = cells[index]
        if (!cell || !cell.resizable)
            return
        const from = layout.widthEms(cell.id) > 0 ? layout.widthEms(cell.id) : (cell.width - (cell.pad || 0)) / Type.bodyPixels
        const least = (leastOf(cell) - (cell.pad || 0)) / Type.bodyPixels
        if (layout.setWidthEms(cell.id, Math.max(Math.min(from, least), from + ems)))
            say(qsTr("%1 %2 characters wide").arg(cell.title).arg(Math.round(layout.widthEms(cell.id) * 2)))
    }
    function fit(index) {
        const cell = cells[index]
        if (cell && layout.fit(cell.id)) {
            say(qsTr("%1 fits what it shows").arg(cell.title))
            return true
        }
        return false
    }
    function fitLine(k) {
        const owner = ownerOf(k)
        const other = owner === cells[k] ? k + 1 : k
        if (fit(indexOfId(owner.id)) || (other < cells.length && fit(other)) || scrolls)
            return
        // Beside a column at its least the line sized the one beyond it.
        for (const cell of [giverOf(k, -1), giverOf(k + 1, 1)])
            if (cell && fit(indexOfId(cell.id)))
                return
    }

    // ---- moving ----
    property int moving: -1
    property real grabOffset: 0
    property real pointerX: 0
    property bool cancelled: false
    // The gap a dragged column would drop into: the count of the other
    // columns whose middle is left of the pointer.
    readonly property int dropGap: {
        if (moving < 0)
            return -1
        let gaps = 0
        for (let i = 0; i < cells.length; ++i)
            if (i !== moving && cells[i].movable && cells[i].x + cells[i].width / 2 < pointerX)
                ++gaps
        return gaps
    }
    // Where the caret stands for dropGap: before the gap-th other movable
    // column, else after the last one.
    readonly property real caretX: {
        if (dropGap < 0)
            return 0
        let seen = 0, last = null
        for (let i = 0; i < cells.length; ++i) {
            if (i === moving || !cells[i].movable)
                continue
            if (seen === dropGap)
                return cells[i].x - gap / 2
            ++seen
            last = cells[i]
        }
        return last ? edgeOf(last) : 0
    }
    // The column moved to the gap, as an index in the layout's order.
    function dropAt(index, gapIndex) {
        const id = cells[index].id
        const others = []
        for (let i = 0; i < cells.length; ++i)
            if (i !== index && cells[i].movable)
                others.push(cells[i].id)
        const order = layout.order.filter(name => name !== id)
        const at = gapIndex < others.length ? order.indexOf(others[gapIndex])
                 : others.length > 0 ? order.indexOf(others[others.length - 1]) + 1 : order.length
        if (layout.move(id, at))
            say(qsTr("%1 moved to column %2").arg(cells[index].title).arg(indexOfId(id) + 1))
    }
    function moveBy(index, step) {
        const cell = cells[index]
        if (!cell || !cell.movable)
            return
        // Past the next movable column, whatever hidden ones lie between.
        let to = index + step
        while (to >= 0 && to < cells.length && !cells[to].movable)
            to += step
        if (to < 0 || to >= cells.length)
            return
        const order = layout.order.filter(name => name !== cell.id)
        const at = order.indexOf(cells[to].id) + (step > 0 ? 1 : 0)
        if (layout.move(cell.id, at)) {
            focusIndex = indexOfId(cell.id)
            say(qsTr("%1 moved to column %2").arg(cell.title).arg(focusIndex + 1))
        }
    }

    // ---- the pointer ----
    // The line under the pointer, or -1.
    property int hoveredDivider: -1
    // The header takes the pointer only over its lines: a handler over the
    // whole row would keep it from the panel's titles beneath - their tooltips
    // and their hover fill. A zone of about 12 px, narrower between narrow
    // columns, never over the middle of a title; the drag starts at the press.
    Repeater {
        model: header.lineCount
        delegate: MouseArea {
            id: zone
            required property int index
            readonly property var owner: index < header.cells.length ? header.ownerOf(index) : null
            readonly property real half: {
                const a = header.cells[index], b = header.cells[index + 1] || a
                if (!a)
                    return 0
                return Math.max(2, Math.min(Math.round(Type.bodyPixels * 0.45),
                                            Math.floor(header.gap / 2 + Math.min(a.width, b.width) / 4)))
            }
            objectName: owner ? "columnDivider_" + owner.id : ""
            x: header.lineOf(index) - half
            width: half * 2
            height: header.height
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.SizeHorCursor
            onContainsMouseChanged: {
                if (containsMouse)
                    header.hoveredDivider = index
                else if (header.hoveredDivider === index)
                    header.hoveredDivider = -1
            }
            onPressed: function(mouse) { header.takeLine(index, mapToItem(header, mouse.x, 0).x) }
            onPositionChanged: function(mouse) { if (pressed) header.dragLine(mapToItem(header, mouse.x, 0).x) }
            onReleased: header.dropLine()
            onCanceled: header.dropLine()
            onDoubleClicked: { header.dropLine(); header.fitLine(index) }
            PlainToolTip {
                visible: zone.containsMouse && header.resizing < 0 && header.moving < 0
                delay: 700
                text: qsTr("Drag to resize. Double-click to fit.")
            }
            Component.onDestruction: {
                if (header.hoveredDivider === index)
                    header.hoveredDivider = -1
                // A column hidden while its line is held takes the line with it.
                if (header.resizing === index)
                    header.dropLine()
            }
        }
    }
    DragHandler {
        id: drag
        objectName: "columnHeaderDrag"
        // While it runs: a title in the hand.
        cursorShape: Qt.ClosedHandCursor
        target: null
        yAxis.enabled: false
        enabled: header.resizing < 0
        dragThreshold: 6
        // Never from an item: a window's button over the titles keeps its press.
        grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
        onActiveChanged: {
            const pressX = centroid.pressPosition.x
            if (active) {
                header.cancelled = false
                const index = header.cellAt(pressX)
                if (index >= 0 && header.cells[index].movable) {
                    header.moving = index
                    header.grabOffset = pressX - header.cells[index].x
                    header.pointerX = centroid.position.x
                }
                return
            }
            if (header.moving >= 0) {
                const y = centroid.position.y
                if (!header.cancelled && y >= -header.height && y <= 2 * header.height)
                    header.dropAt(header.moving, header.dropGap)
                header.moving = -1
            }
        }
        onTranslationChanged: {
            if (header.moving >= 0)
                header.pointerX = centroid.position.x
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: header.moving >= 0 || header.resizing >= 0
        onActivated: {
            header.cancelLine()
            header.cancelled = true
            header.moving = -1
        }
    }
    TapHandler {
        objectName: "columnHeaderMenuTap"
        acceptedButtons: Qt.RightButton
        onTapped: function(eventPoint) { header.openMenu(header.cellAt(eventPoint.position.x)) }
    }

    // ---- what it draws: the lines, the guide, the lifted title, the caret ----
    Repeater {
        model: header.lineCount
        delegate: Rectangle {
            required property int index
            readonly property bool strong: header.resizing === index || header.hoveredDivider === index
                || (header.activeFocus && (header.focusIndex === index || header.focusIndex === index + 1))
            objectName: "columnLine_" + index
            x: Math.round(header.lineOf(index))
            width: 1
            height: header.height
            color: strong ? Theme.outline : Theme.outlineVariant
            Accessible.ignored: true
        }
    }
    Rectangle {
        objectName: "columnResizeGuide"
        visible: header.resizing >= 0
        x: header.resizing >= 0 ? Math.round(header.lineOf(header.resizing)) : 0
        width: 1
        height: header.height + header.guideHeight
        color: Theme.accent
        z: 3
    }
    // While a line is held the cursor stays the resize one, wherever the
    // pointer is.
    MouseArea {
        visible: header.resizing >= 0
        width: header.width
        height: header.height + header.guideHeight
        acceptedButtons: Qt.NoButton
        cursorShape: Qt.SizeHorCursor
        z: 6
    }
    Rectangle {
        objectName: "columnDragGhost"
        visible: header.moving >= 0
        x: header.pointerX - header.grabOffset
        width: header.moving >= 0 ? header.cells[header.moving].width : 0
        height: header.height
        radius: Type.radius
        color: Theme.surfaceBar
        border.color: Theme.outline
        z: 4
        Label {
            anchors.fill: parent
            leftPadding: Type.tight
            rightPadding: Type.tight
            verticalAlignment: Text.AlignVCenter
            text: header.moving >= 0 ? header.cells[header.moving].title : ""
            color: Theme.textPrimary
            font.pointSize: Type.caption
            elide: Text.ElideRight
        }
    }
    Rectangle {
        objectName: "columnDropCaret"
        visible: header.moving >= 0
        x: Math.round(header.caretX - 1)
        y: -2
        width: 2
        height: header.height + 4
        color: Theme.accent
        z: 5
    }

    // ---- the keys ----
    property int focusIndex: 0
    readonly property var focusCell: focusIndex >= 0 && focusIndex < cells.length ? cells[focusIndex] : null
    onCellsChanged: if (focusIndex >= cells.length) focusIndex = Math.max(0, cells.length - 1)
    Rectangle {
        objectName: "columnHeaderFocus"
        visible: header.activeFocus && header.focusCell !== null
        x: header.focusCell ? header.focusCell.x - Type.tight : 0
        width: header.focusCell ? header.focusCell.width + 2 * Type.tight : 0
        height: header.height
        radius: Type.radius
        color: "transparent"
        border.width: 2
        border.color: Theme.focusRing
    }
    Keys.onPressed: function(event) {
        const step = event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 : 0
        const control = (event.modifiers & Qt.ControlModifier) !== 0
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0
        const alt = (event.modifiers & Qt.AltModifier) !== 0
        if (step !== 0 && control && shift) {
            moveBy(focusIndex, step)
        } else if (step !== 0 && alt) {
            sizeBy(focusIndex, step * (shift ? 4 : 1))
        } else if (step !== 0 && !control && !shift) {
            focusIndex = Math.max(0, Math.min(cells.length - 1, focusIndex + step))
        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && shift)) {
            openMenu(focusIndex)
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (focusCell)
                activated(focusCell.id)
        } else if (event.key === Qt.Key_Escape) {
            leave()
        } else {
            return
        }
        event.accepted = true
    }

    // ---- the menu ----
    property int menuIndex: -1
    readonly property var menuCell: menuIndex >= 0 && menuIndex < cells.length ? cells[menuIndex] : null
    function openMenu(index) {
        menuIndex = index
        const cell = menuCell
        menu.popup(header, cell ? cell.x : 0, header.height)
    }
    Menu {
        id: menu
        objectName: "columnHeaderMenu"
        Repeater {
            model: menu.visible ? header.layout.optionalColumns(header.automatic) : []
            MenuItem {
                required property var modelData
                objectName: "columnMenuShow_" + modelData.id
                checkable: true
                checked: modelData.shown
                text: modelData.title
                onTriggered: header.layout.setShown(modelData.id, !modelData.shown)
            }
        }
        Repeater {
            model: menu.visible ? header.extraItems : []
            MenuItem {
                required property var modelData
                objectName: "columnMenuExtra_" + modelData.id
                checkable: true
                checked: modelData.shown
                text: modelData.title
                onTriggered: header.extraToggled(modelData.id)
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "columnMenuFit"
            enabled: header.menuCell !== null && header.layout.widthEms(header.menuCell.id) > 0
            text: header.menuCell ? qsTr("Fit \"%1\"").arg(header.menuCell.title) : qsTr("Fit")
            onTriggered: header.fit(header.menuIndex)
        }
        MenuItem {
            objectName: "columnMenuLeft"
            enabled: header.menuCell !== null && header.menuCell.movable && header.menuIndex > 0
            text: header.menuCell ? qsTr("Move \"%1\" Left").arg(header.menuCell.title) : qsTr("Move Left")
            onTriggered: header.moveBy(header.menuIndex, -1)
        }
        MenuItem {
            objectName: "columnMenuRight"
            enabled: header.menuCell !== null && header.menuCell.movable && header.menuIndex < header.cells.length - 1
            text: header.menuCell ? qsTr("Move \"%1\" Right").arg(header.menuCell.title) : qsTr("Move Right")
            onTriggered: header.moveBy(header.menuIndex, 1)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "columnMenuReset"
            enabled: header.layout.touched
            text: qsTr("Reset Columns")
            onTriggered: if (header.layout.reset()) header.say(qsTr("Columns reset"))
        }
    }
}
