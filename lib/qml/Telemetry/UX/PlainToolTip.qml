// Shared metadata tooltip; text stays plain. One with no text draws nothing:
// an empty one would be a small framed box above its item (BUG-FF). Its own
// background, so the guard holds in any style. MIT.
import QtQuick
import QtQuick.Controls

ToolTip {
    id: plainToolTip
    contentItem: Label {
        visible: plainToolTip.text.length > 0
        textFormat: Text.PlainText
        text: plainToolTip.text
        font: plainToolTip.font
        wrapMode: Text.Wrap
        color: plainToolTip.palette.toolTipText
    }
    background: Rectangle {
        visible: plainToolTip.text.length > 0
        border.color: plainToolTip.palette.dark
        color: plainToolTip.palette.toolTipBase
    }
}
