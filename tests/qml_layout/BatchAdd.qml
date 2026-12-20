import QtQuick
import QtQuick.Controls
import Telemetry.UX

ApplicationWindow {
    width: 760
    height: 520
    visible: true
    color: Theme.surfaceWindow
    // What the checks compare the rows and the header with (BA-4c).
    readonly property int rowHeight: Type.rowHeight
    readonly property color accent: Theme.accent
    // The Batch is a facet of a program's own (UX-4e): batchFake, a BatchList
    // the check makes. The provider is left for what it still plans: a drop
    // from the Device tree.
    QtObject {
        id: fixtureProvider
        objectName: "batchAddFixture"
        // The Device tree's drop (section 16): one item per path.
        function dropOn(dropped, target) {
            return batchFake.addPaths(dropped.map(item => item.path))
        }
    }
    // The selected item as Details shows it: nothing selected here.
    QtObject {
        id: batchItemFixture
        readonly property string selection: ""
        readonly property int item: 0
        readonly property string operation: ""
        readonly property bool connected: true
        readonly property bool busy: false
        readonly property bool commandSelected: false
        readonly property bool serviceSelected: false
        readonly property bool historical: false
        readonly property bool switchable: false
        readonly property bool allowMutations: true
        readonly property string serviceResponseEndpoint: ""
        readonly property var values: batchAddResponses
        readonly property var responses: batchAddResponses
        signal stateChanged()
        signal readFinished(bool published)
    }
    Component.onCompleted: batchFake.setItem(batchItemFixture)
    // What the Device tree's drop hands over: a real JS array, as JSON.parse makes it.
    function dropFromTree() {
        return batchPanel.dropItems([{path: "drop.A"}, {path: "drop.B"}])
    }
    BatchPanel {
        id: batchPanel
        objectName: "batchAddPanel"
        anchors.fill: parent
        batch: batchFake
        provider: fixtureProvider
    }
}
