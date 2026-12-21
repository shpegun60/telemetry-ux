// The endpoint tree's row actions over a nested fixture and a recording provider. MIT.
import QtQuick
import QtQuick.Window
import Telemetry.UX
import Telemetry.Fakes

Window {
    width: 600
    height: 700
    visible: true
    FakeDeviceTree { id: fakeTree; model: treeActionsModel }
    QtObject {
        id: fake
        objectName: "treeActionsProvider"
        property var tree: fakeTree
        property var watch: ScriptedWatch {}
        property bool watchActive: false
        property int submissions: 0
        property var watched: []
        function watchCandidate(index) { return treeActionsModel.candidate(index) }
        function addWatchMany(indexes) {
            ++submissions
            let added = 0, duplicate = 0, unsupported = 0
            const list = watched.slice()
            for (const index of indexes) {
                const path = treeActionsModel.pathOf(index)
                if (!treeActionsModel.candidate(index)) ++unsupported
                else if (list.indexOf(path) >= 0) ++duplicate
                else { list.push(path); ++added }
            }
            watched = list
            return {status: "ok", added: added, duplicate: duplicate, unsupported: unsupported, capacity: 0}
        }
    }
    // Stands for a host dialog: counts the Return keys the panel leaves to it.
    Item {
        objectName: "treeActionsHost"
        property int returns: 0
        anchors.fill: parent
        Keys.onReturnPressed: ++returns
        EndpointTreePanel { objectName: "actionsTree"; anchors.fill: parent; provider: fake }
    }
}
