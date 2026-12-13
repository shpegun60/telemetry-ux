// A slider in the panels' colours: the part passed in the accent, the rest a
// quiet track. Basic's marks the part passed darker, which is lost on a dark
// window. Sized from the type scale, as the check box is.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.Slider {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitHandleWidth + leftPadding + rightPadding,
                            control.horizontal ? 0 : Type.controlHeight)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitHandleHeight + topPadding + bottomPadding,
                             control.horizontal ? Type.controlHeight : 0)

    // Room for the focus ring around the handle.
    padding: 3

    handle: Rectangle {
        x: control.leftPadding + (control.horizontal ? control.visualPosition * (control.availableWidth - width)
                                                     : (control.availableWidth - width) / 2)
        y: control.topPadding + (control.horizontal ? (control.availableHeight - height) / 2
                                                    : control.visualPosition * (control.availableHeight - height))
        implicitWidth: Type.checkSize
        implicitHeight: Type.checkSize
        radius: width / 2
        color: !control.enabled ? Theme.outlineVariant : control.pressed ? Theme.accentPressed : Theme.accent

        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.textPrimary
            visible: control.visualFocus
        }
    }

    background: Rectangle {
        // The track runs between the handle's middles, so its filled part ends
        // under the handle at every place.
        readonly property real inset: control.handle ? control.handle.width / 2 : 0

        x: control.horizontal ? control.leftPadding + inset : (control.width - width) / 2
        y: control.horizontal ? (control.height - height) / 2 : control.topPadding + inset
        implicitWidth: control.horizontal ? 160 : 4
        implicitHeight: control.horizontal ? 4 : 160
        width: control.horizontal ? control.availableWidth - 2 * inset : implicitWidth
        height: control.horizontal ? implicitHeight : control.availableHeight - 2 * inset
        radius: 2
        color: Theme.outlineVariant

        Rectangle {
            x: control.horizontal ? (control.mirrored ? parent.width - width : 0) : 0
            y: control.horizontal ? 0 : parent.height - height
            width: control.horizontal ? control.position * parent.width : parent.width
            height: control.horizontal ? parent.height : control.position * parent.height
            radius: parent.radius
            color: control.enabled ? Theme.accentPressed : Theme.textDisabled
        }
    }
}
