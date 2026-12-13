// The fill of a tree's row, as every tree draws it (NT-1): the selection, full
// while the tree has the keyboard and quiet while it does not, the hover, or
// every second row a shade apart from the panel behind. MIT.
import QtQuick

Rectangle {
    // The TreeViewDelegate it lies behind.
    required property var row
    color: row.highlighted ? (row.treeView && row.treeView.activeFocus ? Theme.stateSelected : Theme.stateSelectedInactive)
         : row.hovered ? Theme.stateHover
         : row.row % 2 === 1 ? Theme.surfaceAlternate : "transparent"
}
