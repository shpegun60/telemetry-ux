// Details, the Batch or the Watchlist over the real provider of an in-process
// device: what the defaults of a device are checked in (DF-1). MIT.
import QtQuick
import QtQuick.Window
import Telemetry.UX

Window {
    id: window
    required property var device
    // "details", "batch" or "watch"
    required property string view
    x: 100
    y: 100
    width: 520
    height: 480
    visible: true
    color: Theme.surfaceWindow
    EndpointPanel {
        id: details
        objectName: "details"
        anchors.fill: parent
        provider: visible ? window.device : null
        reducedMotion: true
        visible: window.view === "details"
    }
    Loader {
        anchors.fill: parent
        active: window.view !== "details"
        sourceComponent: window.view === "batch" ? batch : watch
    }
    Component { id: batch; BatchPanel { provider: window.device; reducedMotion: true } }
    Component { id: watch; WatchlistPanel { objectName: "watch"; provider: window.device; collapsible: false } }
    // What the checks reach through the panels' own functions.
    function begin(panel, tree, row) {
        panel.setCurrentRow(tree, row)
        tree.forceActiveFocus()
        const item = tree.itemAtCell(Qt.point(0, row))
        return !!item && !!item.valueItem && item.valueItem.begin()
    }
    function beginCell(tree, row, cell) {
        const item = tree.itemAtCell(Qt.point(0, row))
        return !!item && item.beginCell(cell)
    }
    function openMenu(panel, tree, row) { panel.openMenu(tree, row); return true }
    // The menu of a selection of the Watchlist's rows, from first on.
    function openWatchMenu(panel, list, first, count) {
        panel.rows.select(first)
        if (count > 1)
            panel.rows.selectRange(first + count - 1)
        panel.openRowMenu(first, list.itemAtIndex(first), 10, 10)
        return true
    }
}
