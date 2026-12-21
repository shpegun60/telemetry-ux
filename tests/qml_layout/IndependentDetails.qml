// Details over backends of someone's own (UX-4c): no provider, no session, no
// protocol - an EndpointDetails handed to each panel. A Field, a Command, a
// Service and a panel with no actions (read-only, as the Batch's item pane is),
// and one handed nothing.
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Telemetry.UX

Window {
    width: 1700
    height: 560
    visible: true
    color: Theme.surfaceWindow
    RowLayout {
        anchors.fill: parent
        spacing: 0
        EndpointPanel { objectName: "ownField"; details: ownFieldDetails; declarations: ownDeclarations; Layout.fillWidth: true; Layout.fillHeight: true }
        EndpointPanel { objectName: "ownCommand"; details: ownCommandDetails; Layout.fillWidth: true; Layout.fillHeight: true }
        EndpointPanel { objectName: "ownService"; details: ownServiceDetails; Layout.fillWidth: true; Layout.fillHeight: true }
        EndpointPanel { objectName: "ownReadOnly"; details: ownReadOnlyDetails; Layout.fillWidth: true; Layout.fillHeight: true }
        EndpointPanel { objectName: "ownNothing"; Layout.fillWidth: true; Layout.fillHeight: true }
    }
    // What a check does to a table's cell as the user does: its own setText.
    function typeInto(panelName, row, text) {
        const panel = find(contentItem, panelName)
        const tree = find(panel, "valueTree")
        return tree.itemAtCell(Qt.point(0, row)).valueItem.setText(text)
    }
    function find(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.data ? item.data : []
        for (let i = 0; i < kids.length; ++i) {
            const found = find(kids[i], name)
            if (found)
                return found
        }
        return null
    }
}
