// A TreeView as every tree of the house sets it up: a zoom that changes the
// row height lays the rows out again, the selection model is the view's own,
// Tab leaves the view and the arrows move within it as in any grid (TableView
// itself would step through every cell first, S4-E), and the one column is as
// wide as the view. The panel gives it the model, the delegate and its keys.
// MIT.
import QtQuick
import QtQuick.Controls
import QtQml.Models

TreeView {
    id: tree
    // A zoom changes the row height: the rows already laid out follow it.
    Connections {
        target: Type
        function onRowHeightChanged() { Qt.callLater(function() { if (tree) tree.forceLayout() }) }
    }
    clip: true
    activeFocusOnTab: true
    selectionModel: ItemSelectionModel { model: tree.model }
    // Ctrl+Tab goes on to who has it: the tabs around, or the window.
    Keys.onTabPressed: event => leave(event, true)
    Keys.onBacktabPressed: event => leave(event, false)
    function leave(event, forward) {
        event.accepted = !(event.modifiers & Qt.ControlModifier)
        if (event.accepted)
            tree.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    columnWidthProvider: function() { return Math.max(1, tree.width) }
    onWidthChanged: Qt.callLater(function() { if (tree) tree.forceLayout() })
    ScrollBar.vertical: ScrollBar {}
}
