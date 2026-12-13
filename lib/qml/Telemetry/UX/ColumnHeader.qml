// The gestures of a header row (CO-1, the client's doc/COLUMNS_IN_EVERY_VIEW.md),
// over the titles a panel draws itself: drag the gap between two titles to
// size the column on its left (on its right where the columns hang from the
// right edge, fromRight), double-click it to give the column back to the
// panel, drag a title to move its column (Esc puts it back), right-click for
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
    // title, movable, resizable}], x and width in this item's pixels.
    property var cells: []
    // The gap between two columns: a divider sits in its middle.
    property real gap: Type.columnGap
    // How far down the resize guide runs below the header: the rows' height.
    property real guideHeight: 0
    // What the panel shows by itself, by id, for the menu's checks.
    property var automatic: ({})
    // Columns hung from the right edge (the Device tree's): the gap left of a
    // column sizes it, and dragging it left widens it.
    property bool fromRight: false
    // Items of the panel's own for the menu's top, after the layout's
    // optional columns: [{id, title, shown}] - the Watchlist's Min, Max, ...
    property var extraItems: []

    // Esc: the keys go back to the rows.
    signal leave()
    // Enter on a title, or a click the panel handles itself (a sort).
    signal activated(string id)
    // One of extraItems chosen in the menu.
    signal extraToggled(string id)

    activeFocusOnTab: true
    Accessible.role: Accessible.ColumnHeader
    Accessible.name: focusCell ? focusCell.title : qsTr("Columns")
    Accessible.description: focusCell
        ? qsTr("Column %1 of %2, %3 characters wide. Ctrl+Shift+Left or Right moves it; Alt+Left or Right resizes it; Shift+F10 for more.")
              .arg(focusIndex + 1).arg(cells.length).arg(Math.round(focusCell.width / Type.bodyPixels * 2))
        : ""

    // ---- where the pointer is ----
    readonly property real hitHalf: Math.max(3, Math.round(Type.bodyPixels * 0.25))
    function edgeOf(cell) { return cell.x + cell.width + gap / 2 }
    // Where a column's own divider stands: its right gap, or its left one
    // when the columns hang from the right edge.
    function dividerOf(cell) { return fromRight ? cell.x - gap / 2 : edgeOf(cell) }
    // The resizable column whose divider is under x, or -1.
    function dividerAt(x) {
        for (let i = 0; i < cells.length; ++i)
            if (cells[i].resizable && Math.abs(x - dividerOf(cells[i])) <= hitHalf)
                return i
        return -1
    }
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

    // ---- sizing ----
    property int resizing: -1
    property real resizeFrom: 0
    function resizeTo(index, width) {
        const cell = cells[index]
        if (cell && cell.resizable)
            layout.setWidthEms(cell.id, Math.max(1, width) / Type.bodyPixels)
    }
    function sizeBy(index, ems) {
        const cell = cells[index]
        if (!cell || !cell.resizable)
            return
        const from = layout.widthEms(cell.id) > 0 ? layout.widthEms(cell.id) : cell.width / Type.bodyPixels
        if (layout.setWidthEms(cell.id, Math.max(1, from + ems)))
            say(qsTr("%1 %2 characters wide").arg(cell.title).arg(Math.round(layout.widthEms(cell.id) * 2)))
    }
    function fit(index) {
        const cell = cells[index]
        if (cell && layout.fit(cell.id))
            say(qsTr("%1 fits what it shows").arg(cell.title))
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
    // The divider under the pointer, or -1.
    property int hoveredDivider: -1
    // The header takes the hover only over its dividers: a HoverHandler over
    // the whole row would keep it from the panel's titles beneath - their
    // tooltips and their hover fill. Over a divider: the resize cursor and
    // what a drag and a double-click do.
    Repeater {
        model: header.cells
        delegate: Item {
            required property var modelData
            required property int index
            objectName: "columnDivider_" + modelData.id
            visible: modelData.resizable === true
            x: header.dividerOf(modelData) - header.hitHalf
            width: header.hitHalf * 2
            height: header.height
            HoverHandler {
                id: dividerHover
                cursorShape: Qt.SizeHorCursor
                onHoveredChanged: {
                    if (hovered)
                        header.hoveredDivider = index
                    else if (header.hoveredDivider === index)
                        header.hoveredDivider = -1
                }
            }
            PlainToolTip {
                visible: dividerHover.hovered && header.resizing < 0 && header.moving < 0
                delay: 700
                text: qsTr("Drag to resize. Double-click to fit.")
            }
            // New cells make new zones: the next move finds the hovered one.
            Component.onDestruction: if (header.hoveredDivider === index) header.hoveredDivider = -1
        }
    }
    DragHandler {
        id: drag
        objectName: "columnHeaderDrag"
        // While it runs: sizing, or a title in the hand.
        cursorShape: header.resizing >= 0 ? Qt.SizeHorCursor : Qt.ClosedHandCursor
        target: null
        yAxis.enabled: false
        dragThreshold: 6
        onActiveChanged: {
            const pressX = centroid.pressPosition.x
            if (active) {
                header.cancelled = false
                const divider = header.dividerAt(pressX)
                if (divider >= 0) {
                    header.resizing = divider
                    header.resizeFrom = header.cells[divider].width
                    return
                }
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
            header.resizing = -1
        }
        onTranslationChanged: {
            if (header.resizing >= 0)
                header.resizeTo(header.resizing, header.resizeFrom + (header.fromRight ? -translation.x : translation.x))
            else if (header.moving >= 0)
                header.pointerX = centroid.position.x
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: header.moving >= 0
        onActivated: {
            header.cancelled = true
            header.moving = -1
        }
    }
    TapHandler {
        objectName: "columnHeaderTap"
        acceptedButtons: Qt.LeftButton
        onDoubleTapped: function(eventPoint) {
            const divider = header.dividerAt(eventPoint.position.x)
            if (divider >= 0)
                header.fit(divider)
        }
    }
    TapHandler {
        objectName: "columnHeaderMenuTap"
        acceptedButtons: Qt.RightButton
        onTapped: function(eventPoint) { header.openMenu(header.cellAt(eventPoint.position.x)) }
    }

    // ---- what it draws: a divider, the guide, the lifted title, the caret ----
    Rectangle {
        objectName: "columnHeaderDivider"
        readonly property int at: header.resizing >= 0 ? header.resizing
                                : header.hoveredDivider < header.cells.length ? header.hoveredDivider : -1
        visible: at >= 0
        x: at >= 0 ? Math.round(header.dividerOf(header.cells[at])) : 0
        width: 1
        height: header.height
        color: Theme.outline
    }
    Rectangle {
        objectName: "columnResizeGuide"
        visible: header.resizing >= 0
        x: header.resizing >= 0 ? Math.round(header.dividerOf(header.cells[header.resizing])) : 0
        width: 1
        height: header.height + header.guideHeight
        color: Theme.accent
        z: 3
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
