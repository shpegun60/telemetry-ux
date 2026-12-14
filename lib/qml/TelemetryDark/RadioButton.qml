// A radio button as the check box is: sized from the type scale, the choice a dot.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import Telemetry.UX

T.RadioButton {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding, Type.controlHeight)

    padding: Type.tight
    spacing: Type.spacing

    indicator: Rectangle {
        implicitWidth: Type.checkSize
        implicitHeight: Type.checkSize
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: width / 2
        color: control.down ? control.palette.light : control.palette.base
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.focusRing : control.enabled ? control.palette.mid : Theme.outlineVariant

        Rectangle {
            anchors.centerIn: parent
            width: 2 * Math.round(parent.width * 0.25)
            height: width
            radius: width / 2
            color: control.enabled ? control.palette.text : Theme.textDisabled
            visible: control.checked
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
