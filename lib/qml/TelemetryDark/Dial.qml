// A dial in the panels' colours: a quiet arc, the part up to the value in the
// accent, and a mark at the value. The value itself is the program's to write in
// the middle.
import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import Telemetry.UX

T.Dial {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    background: Item {
        id: face
        readonly property real across: Math.min(width, height)
        readonly property real stroke: Math.max(4, across * 0.05)
        readonly property real reach: across / 2 - stroke / 2 - 3
        implicitWidth: 6 * Type.controlHeight
        implicitHeight: 6 * Type.controlHeight

        component Arc: ShapePath {
            id: arc
            property real to: 0
            fillColor: "transparent"
            strokeWidth: face.stroke
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: face.width / 2
                centerY: face.height / 2
                radiusX: face.reach
                radiusY: face.reach
                // Qt's angles begin at three o'clock, a dial's at twelve.
                startAngle: control.startAngle - 90
                sweepAngle: arc.to - control.startAngle
            }
        }
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            Arc { to: control.endAngle; strokeColor: Theme.outlineVariant }
            Arc { to: control.angle; strokeColor: control.enabled ? Theme.accentPressed : Theme.textDisabled }
        }
        Rectangle {
            anchors.centerIn: parent
            width: face.across
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.focusRing
            visible: control.visualFocus
        }
    }

    handle: Rectangle {
        id: mark
        x: control.background.x + control.background.width / 2 - width / 2
        y: control.background.y + control.background.height / 2 - height / 2
        width: Type.checkSize
        height: width
        radius: width / 2
        color: !control.enabled ? Theme.textDisabled : control.pressed ? Theme.accentPressed : Theme.accent
        transform: [
            Translate { y: -control.background.reach },
            Rotation {
                angle: control.angle
                origin.x: mark.width / 2
                origin.y: mark.height / 2
            }
        ]
    }
}
