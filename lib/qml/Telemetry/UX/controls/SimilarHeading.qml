// The word over rows that are only near to what was typed, where nothing is found (FD-2).
// May still change. MIT.
import QtQuick
import QtQuick.Controls

Label {
    z: 2
    leftPadding: Type.padding
    rightPadding: Type.padding
    verticalAlignment: Text.AlignVCenter
    textFormat: Text.PlainText
    text: qsTr("Similar")
    elide: Text.ElideRight
    font.pointSize: Type.caption
    color: Theme.textMuted
    background: Rectangle { color: Theme.surface }
    Accessible.role: Accessible.Heading
    Accessible.name: qsTr("Similar to what was typed; nothing is found")
}
