// Text fields that read on the dark window: a dark fill, a visible border, and
// a teal focus border two pixels wide, so the field being typed in stands out.
import QtQuick
import Telemetry.UX
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: control
    color: enabled ? Theme.textPrimary : Theme.textDisabled
    placeholderTextColor: Theme.textMuted
    selectionColor: Theme.stateSelected
    selectedTextColor: Theme.selectedForeground
    // A control high: the text with a little room, never Basic's 6 px.
    topPadding: Type.tight
    bottomPadding: Type.tight
    leftPadding: Type.padding
    rightPadding: Type.padding
    background: Rectangle {
        implicitWidth: Math.round(Type.controlHeight * 7)
        implicitHeight: Type.controlHeight
        radius: Type.radius
        color: control.enabled ? Theme.surfaceWindow : Theme.surfaceDisabled
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.focusRing : Theme.outline
    }
}
