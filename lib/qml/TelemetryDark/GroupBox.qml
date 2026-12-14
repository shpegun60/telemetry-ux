// Things that belong together, under their name: a quiet frame, the name above it
// as a section's label is written.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.GroupBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding,
                            implicitLabelWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    spacing: Type.spacing
    padding: Type.groupSpacing
    topPadding: padding + (implicitLabelWidth > 0 ? implicitLabelHeight + spacing : 0)

    label: Text {
        width: control.width
        text: control.title
        font.family: control.font.family
        font.pointSize: Type.caption
        font.weight: Type.headingWeight
        color: control.enabled ? Theme.textMuted : Theme.textDisabled
        elide: Text.ElideRight
    }

    background: Rectangle {
        y: control.topPadding - control.bottomPadding
        width: parent.width
        height: parent.height - control.topPadding + control.bottomPadding
        radius: Type.radius
        color: "transparent"
        border.color: Theme.outlineVariant
    }
}
