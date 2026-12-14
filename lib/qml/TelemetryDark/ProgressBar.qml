// How far something is: the part done in the accent on a quiet track. Not known how
// far, a piece of it passes along the track; with motion reduced the track is
// filled faintly and stands still.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.ProgressBar {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    contentItem: Item {
        implicitWidth: 120
        implicitHeight: 4
        clip: control.indeterminate

        Rectangle {
            id: done
            readonly property bool moves: control.indeterminate && !Motion.reduced
            x: control.mirrored && !control.indeterminate ? parent.width - width : 0
            y: (parent.height - height) / 2
            width: control.indeterminate ? (moves ? parent.width * 0.3 : parent.width) : control.position * parent.width
            height: 4
            radius: 2
            opacity: control.indeterminate && !moves ? 0.4 : 1
            color: control.enabled ? Theme.accentPressed : Theme.textDisabled

            XAnimator on x {
                running: done.moves && control.visible
                loops: Animation.Infinite
                from: -done.width
                to: control.availableWidth
                duration: 1400
            }
        }
    }

    background: Rectangle {
        implicitWidth: 160
        implicitHeight: 4
        y: (control.height - height) / 2
        height: 4
        radius: 2
        color: Theme.outlineVariant
    }
}
