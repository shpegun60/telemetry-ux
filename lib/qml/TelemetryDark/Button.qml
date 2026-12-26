// Telemetry's button: the Basic button, except a checked one - a segment of a
// mode switch, a toggle - which takes the selection's quiet fill, labelled in
// the selected foreground, so the chosen segment reads as chosen, never as
// disabled, and the accent stays the primary action's and the current file
// tab's alone; and a disabled one, filled and labelled in the disabled
// colours, so it never looks as if it could be pressed.
// A highlighted button, and the accepting one of a dialog - the action named
// by its verb - carry the accent. The dialog's is `accented`, not
// `highlighted`: a button box sets `highlighted` false on its buttons after
// making them, which would undo a binding there (Qt 6.12).
// Focus from the keyboard is the focus ring's 2 px frame on every button, a
// flat one included, and never a change of the label's colour: the palette's
// highlight is the selection's quiet fill, 2.4:1 on the window. An accented
// button has the ring's colour itself: its frame is the label's, just inside
// the edge, so the button keeps its shape and nothing is cut beside it.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T
import Telemetry.UX

T.Button {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    // Compact, as an IDE's: as tall as a control, the text with a little room.
    verticalPadding: Type.tight
    horizontalPadding: Type.padding + Type.spacing
    spacing: Type.spacing
    // A dialog's safe way on when it is not its accepting button (the
    // device's version, not "Write anyway"): set by the dialog.
    property bool primary: false
    readonly property bool accented: highlighted || primary
                                     || T.DialogButtonBox.buttonRole === T.DialogButtonBox.AcceptRole
                                     || T.DialogButtonBox.buttonRole === T.DialogButtonBox.YesRole

    readonly property color labelColor: !control.enabled ? Theme.textDisabled
        : control.checked ? Theme.selectedForeground
        : control.accented ? Theme.accentForeground
        : control.flat && !control.down ? control.palette.windowText
        : control.palette.buttonText

    icon.width: Type.iconSize
    icon.height: Type.iconSize
    icon.color: labelColor

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display

        icon: control.icon
        text: control.text
        font: control.font
        color: control.labelColor
    }

    background: Rectangle {
        implicitWidth: Math.round(Type.controlHeight * 2.5)
        implicitHeight: Type.controlHeight
        radius: Type.radius
        visible: !control.flat || control.down || control.checked || control.accented || control.visualFocus
        color: !control.enabled ? Theme.surfaceDisabled
             : control.flat && !control.down && !control.checked && !control.accented ? "transparent"
             : control.accented ? (control.down ? Theme.accentPressed : Theme.accent)
             : Color.blend(control.checked ? Theme.stateSelected : control.palette.button,
                           control.palette.mid, control.down ? 0.5 : 0.0)
        border.color: control.visualFocus ? Theme.focusRing : control.palette.windowText
        border.width: control.visualFocus ? 2 : 0

        Rectangle {
            visible: control.visualFocus && control.accented && control.enabled
            anchors.fill: parent
            anchors.margins: 2
            radius: Math.max(0, parent.radius - 1)
            color: "transparent"
            border.color: Theme.accentForeground
            border.width: 2
        }
    }
}
