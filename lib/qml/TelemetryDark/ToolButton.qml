// A compact tool button: the Basic one, a control high and at least square,
// its icon at the type scale's icon size.
import QtQuick
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.ToolButton {
    implicitWidth: Math.max(Type.controlHeight, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(Type.controlHeight, implicitContentHeight + topPadding + bottomPadding)
    padding: Type.tight
    horizontalPadding: text.length > 0 && display !== Basic.AbstractButton.IconOnly ? Type.padding : Type.tight
    spacing: Type.spacing
    icon.width: Type.iconSize
    icon.height: Type.iconSize
}
