// A switch in the panels' colours: on, the track filled with the accent and the
// knob at its end; off, an outlined track and the knob at its start. Two cues, the
// place and the fill, so it reads without the colour. Sized from the type scale.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import Telemetry.UX

T.Switch {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding, Type.controlHeight)

    padding: Type.tight
    spacing: Type.spacing

    indicator: Rectangle {
        implicitWidth: 2 * Type.checkSize
        implicitHeight: Type.checkSize + 2
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2
        color: !control.checked ? "transparent" : control.enabled ? (control.down ? Theme.accentPressed : Theme.accent) : Theme.textDisabled
        border.width: control.visualFocus ? 2 : control.checked ? 0 : 1
        border.color: control.visualFocus ? (control.checked ? Theme.textPrimary : Theme.focusRing)
                                          : control.enabled ? Theme.outline : Theme.outlineVariant

        Rectangle {
            readonly property int inset: 3
            x: Math.max(inset, Math.min(parent.width - width - inset, control.visualPosition * parent.width - width / 2))
            y: (parent.height - height) / 2
            width: parent.height - 2 * inset
            height: width
            radius: width / 2
            color: control.checked ? Theme.accentForeground : control.enabled ? Theme.textSecondary : Theme.textDisabled
            Behavior on x {
                enabled: !control.down && !Motion.reduced
                NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
            }
        }
    }

    contentItem: CheckLabel {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.windowText : Theme.textDisabled
    }
}
