// Text over several lines, framed as the text field is.
import QtQuick
import Telemetry.UX
import QtQuick.Controls.Basic as Basic

Basic.TextArea {
    id: control
    color: enabled ? Theme.textPrimary : Theme.textDisabled
    placeholderTextColor: Theme.textMuted
    selectionColor: Theme.stateSelected
    selectedTextColor: Theme.selectedForeground
    topPadding: Type.tight
    bottomPadding: Type.tight
    leftPadding: Type.padding
    rightPadding: Type.padding
    background: Rectangle {
        implicitWidth: Math.round(Type.controlHeight * 7)
        implicitHeight: 3 * Type.controlHeight
        radius: Type.radius
        color: control.enabled ? Theme.surfaceWindow : Theme.surfaceDisabled
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.focusRing : Theme.outline
    }
}
