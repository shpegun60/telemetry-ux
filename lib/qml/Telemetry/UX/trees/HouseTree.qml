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
    // Ctrl+Tab goes on to who has it: the tabs around, or the window. TreeView would step through its rows by it, as by Tab,
    // so it has no keys of its own while that one passes.
    keyNavigationEnabled: !own.passing
    QtObject {
        id: own
        property bool passing: false
    }
    Keys.onTabPressed: event => leave(event, true)
    Keys.onBacktabPressed: event => leave(event, false)
    function leave(event, forward) {
        event.accepted = !(event.modifiers & Qt.ControlModifier)
        if (event.accepted) {
            tree.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
        } else {
            own.passing = true
            Qt.callLater(() => { if (tree) own.passing = false })
        }
    }
    columnWidthProvider: function() { return Math.max(1, tree.width) }
    onWidthChanged: Qt.callLater(function() { if (tree) tree.forceLayout() })
    ScrollBar.vertical: ScrollBar {}
}
