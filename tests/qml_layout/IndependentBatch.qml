// The Batch over a list of a program's own (UX-4e): no provider, no session, no
// protocol - a BatchList handed to the panel.
import QtQuick
import QtQuick.Window
import Telemetry.UX

Window {
    width: 760
    height: 520
    visible: true
    color: Theme.surfaceWindow
    BatchPanel {
        objectName: "ownBatch"
        anchors.fill: parent
        batch: ownList
    }
}
