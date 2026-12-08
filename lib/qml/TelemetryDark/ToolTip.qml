// Tooltips: one with no text draws nothing. An empty one would be a small
// framed box above its item; such a box was seen over the Device tree's find
// field (BUG-FF, its trigger not reproduced). MIT.
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ToolTip {
    id: control
    contentItem: Text {
        visible: control.text.length > 0
        text: control.text
        font: control.font
        wrapMode: Text.Wrap
        color: control.palette.toolTipText
    }
    background: Rectangle {
        visible: control.text.length > 0
        border.color: control.palette.dark
        color: control.palette.toolTipBase
    }
}
