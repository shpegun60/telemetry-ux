// Which branch of a TreeView the current row is in, for the brighter guide its
// rows draw (TreeGuides): the branch's level and its rows, from and to
// (TreeBranch.span()). Followed as the current row moves and branches open
// and fold. MIT.
import QtQuick
import "TreeBranch.js" as TreeBranch
import "TreeKeys.js" as TreeKeys

QtObject {
    id: guide
    required property TreeView view
    property int level: -1
    property int from: 0
    property int to: -1

    function holds(row) { return row >= from && row <= to }
    function update() {
        const span = view && view.model
            ? TreeBranch.span(view, view.currentRow, row => view.model.hasChildren(view.index(row, 0)),
                              row => TreeKeys.parentRow(view, row)) : null
        level = span ? span.level : -1
        from = span ? span.from : 0
        to = span ? span.to : -1
    }

    // A timer, not Qt.callLater: the view may be gone by the next turn.
    property Timer later: Timer { interval: 0; onTriggered: guide.update() }
    property Connections changes: Connections {
        target: guide.view
        function onCurrentRowChanged() { guide.later.restart() }
        function onRowsChanged() { guide.later.restart() }
        function onModelChanged() { guide.later.restart() }
    }
}
