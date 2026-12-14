// Two ends of a range on one track, as the slider has one: the part between them in
// the accent.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.RangeSlider {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            first.implicitHandleWidth + leftPadding + rightPadding,
                            second.implicitHandleWidth + leftPadding + rightPadding,
                            control.horizontal ? 0 : Type.controlHeight)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             first.implicitHandleHeight + topPadding + bottomPadding,
                             second.implicitHandleHeight + topPadding + bottomPadding,
                             control.horizontal ? Type.controlHeight : 0)

    padding: 3

    component End: Rectangle {
        required property var node
        x: control.leftPadding + (control.horizontal ? node.visualPosition * (control.availableWidth - width)
                                                     : (control.availableWidth - width) / 2)
        y: control.topPadding + (control.horizontal ? (control.availableHeight - height) / 2
                                                    : node.visualPosition * (control.availableHeight - height))
        implicitWidth: Type.checkSize
        implicitHeight: Type.checkSize
        radius: width / 2
        color: !control.enabled ? Theme.outlineVariant : node.pressed ? Theme.accentPressed : Theme.accent
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.textPrimary
            visible: parent.activeFocus
        }
    }
    first.handle: End { node: control.first }
    second.handle: End { node: control.second }

    background: Rectangle {
        readonly property real inset: Type.checkSize / 2
        x: control.horizontal ? control.leftPadding + inset : (control.width - width) / 2
        y: control.horizontal ? (control.height - height) / 2 : control.topPadding + inset
        implicitWidth: control.horizontal ? 160 : 4
        implicitHeight: control.horizontal ? 4 : 160
        width: control.horizontal ? control.availableWidth - 2 * inset : implicitWidth
        height: control.horizontal ? implicitHeight : control.availableHeight - 2 * inset
        radius: 2
        color: Theme.outlineVariant

        Rectangle {
            readonly property real span: control.second.position - control.first.position
            x: !control.horizontal ? 0 : (control.mirrored ? 1 - control.second.position : control.first.position) * parent.width
            y: control.horizontal ? 0 : (1 - control.second.position) * parent.height
            width: control.horizontal ? span * parent.width : parent.width
            height: control.horizontal ? parent.height : span * parent.height
            radius: parent.radius
            color: control.enabled ? Theme.accentPressed : Theme.textDisabled
        }
    }
}
