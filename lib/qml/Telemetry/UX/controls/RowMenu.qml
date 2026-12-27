// The menu of a row, in one order in every window that lists rows (NT-1):
// what the row does, then Copy, then what saves or removes it - the panel's
// own items, RowMenuItem and RowMenuSeparator - and after them what every tree
// has: Expand all under, Collapse all under, Collapse all, and Properties last.
// A section nobody sees leaves no separator behind.
//
// The panel fills in what its items ask about the row before it opens the menu
// with openAt(), at the row: at the pointer for a click, under the row's start
// for the Menu key. Copy path names Alt+Shift+C everywhere, the key every
// window has. MIT.
import QtQuick
import QtQuick.Controls

Menu {
    id: menu

    // The tree the row is in, as TreeKeys.js takes it, and the row; no tree
    // for a flat list. Set at each opening, by openAt().
    property var tree: null
    property int treeRow: -1
    readonly property bool branch: !!tree && treeRow >= 0 && treeRow < tree.rows && tree.hasChildren(treeRow)
    // Whether the row has properties to show.
    property bool hasProperties: false
    // The names the panel's checks know the shared items by.
    property string propertiesName: "rowMenuProperties"
    // Letters underlined, where the panel's own items have them.
    property bool letters: false
    signal propertiesRequested()

    // item is the row; x and y where in it, its start from the keyboard. The menu
    // stands there and is not the row's: a row can go while its menu is open -
    // the list is cleared, the device is gone - and a menu whose item is no more
    // is out of sight and yet not closed, which takes every shortcut from the
    // window until this same menu is opened again.
    function openAt(item, x, y, inTree, row) {
        tree = inTree || null
        treeRow = row === undefined ? -1 : row
        tidy()
        const at = item.mapToItem(own.home, x === undefined ? Type.padding : x, y === undefined ? item.height : y)
        popup(own.home, at.x, at.y)
    }
    // What the menu was made in: the panel or the view that has the rows.
    QtObject {
        id: own
        property Item home: null
    }
    // The array of numbers that a row's path names or is in, where the panel's
    // host listens to arrayPictureRequested; else "", and no item for it.
    function pictureOf(panel, path) {
        return panel.declarations && path.length > 0 && Listeners.any(panel, "arrayPictureRequested")
            ? panel.declarations.properties(path).array || "" : ""
    }
    function lettered(text) { return letters ? text : text.replace("&", "") }

    // A separator stands between two sections on show; a submenu says by its
    // own `offered` whether the row has it. An item's `visible` is no answer
    // here: nothing in a closed menu is visible.
    function tidy() {
        let above = false, waiting = null
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (!item)
                continue
            if (item instanceof RowMenuSeparator) {
                item.offered = false
                if (above)
                    waiting = item
                continue
            }
            let offered = item.offered !== false
            if (item.subMenu) {
                offered = item.subMenu.offered !== false
                item.visible = offered
                item.height = offered ? item.implicitHeight : 0
                item.activeFocusOnTab = offered
            }
            if (!offered)
                continue
            if (waiting) {
                waiting.offered = true
                waiting = null
            }
            above = true
        }
    }

    property RowMenuSeparator foldSeparator: RowMenuSeparator {}
    property RowMenuItem expandUnderItem: RowMenuItem {
        objectName: "treeMenuExpandAll"
        offered: menu.branch
        text: menu.lettered(qsTr("&Expand all under\t*"))
        onTriggered: menu.tree.expandUnder(menu.treeRow)
    }
    property RowMenuItem collapseUnderItem: RowMenuItem {
        objectName: "treeMenuCollapseUnder"
        offered: menu.branch
        text: menu.lettered(qsTr("Collapse all &under\t-"))
        onTriggered: menu.tree.collapseUnder(menu.treeRow)
    }
    property RowMenuItem collapseAllItem: RowMenuItem {
        objectName: "treeMenuCollapseAll"
        offered: !!menu.tree && !!menu.tree.collapseAll
        text: menu.lettered(qsTr("Co&llapse all"))
        onTriggered: menu.tree.collapseAll()
    }
    property RowMenuSeparator propertiesSeparator: RowMenuSeparator {}
    property RowMenuItem propertiesItem: RowMenuItem {
        objectName: menu.propertiesName
        offered: menu.hasProperties
        text: menu.lettered(qsTr("P&roperties\tAlt+Enter"))
        onTriggered: menu.propertiesRequested()
    }
    // After the panel's own items, which are declared by then.
    Component.onCompleted: {
        own.home = parent
        for (const item of [foldSeparator, expandUnderItem, collapseUnderItem, collapseAllItem, propertiesSeparator, propertiesItem])
            addItem(item)
    }
}
