// The Device tree over a backend of someone's own (UX-4b): no provider, no
// session, no protocol - a plain model and facets handed to the panel one by
// one. The second window has no previews, no drops and no declarations.
import QtQuick
import QtQuick.Window
import Telemetry.UX

Window {
    width: 460
    height: 520
    visible: true
    color: Theme.surfaceWindow
    EndpointTreePanel {
        objectName: "ownTree"
        anchors.fill: parent
        framed: false
        tree: ownFull
        drops: ownDrops
        declarations: ownDeclarations
        modbusMap: ownMap
    }
    Window {
        width: 460
        height: 520
        visible: true
        color: Theme.surfaceWindow
        EndpointTreePanel {
            objectName: "bareTree"
            anchors.fill: parent
            framed: false
            tree: ownBare
        }
    }
    // No facet at all, and a provider that has none: the empty tree, never a
    // dereference of a null facet.
    Window {
        width: 300
        height: 300
        visible: true
        EndpointTreePanel { objectName: "noFacets"; anchors.fill: parent }
    }
    Window {
        width: 300
        height: 300
        visible: true
        EndpointTreePanel { objectName: "plainProvider"; anchors.fill: parent; provider: QtObject {} }
    }
}
