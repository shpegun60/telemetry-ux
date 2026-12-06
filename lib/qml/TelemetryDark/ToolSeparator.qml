// A compact tool separator: a line three quarters of a control high, with a
// little room either side, so it never makes a toolbar taller than its controls.
import QtQuick
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.ToolSeparator {
    id: control
    padding: control.vertical ? Type.tight : 0
    verticalPadding: control.vertical ? 0 : Type.tight
    contentItem: Rectangle {
        implicitWidth: control.vertical ? 1 : Math.round(Type.controlHeight * 0.75)
        implicitHeight: control.vertical ? Math.round(Type.controlHeight * 0.75) : 1
        color: Theme.outline
    }
}
