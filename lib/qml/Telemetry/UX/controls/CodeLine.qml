// A line of a program's code in a sentence of the window: in the fixed font, on a field of its own, to be marked and
// copied. May still change. MIT.
import QtQuick

Rectangle {
    id: line
    property string code: ""
    implicitWidth: words.implicitWidth + 2 * Type.groupSpacing
    implicitHeight: words.implicitHeight + 2 * Type.tight
    radius: Type.radius
    color: Theme.surface
    border.color: Theme.outlineVariant
    TextEdit {
        id: words
        objectName: "codeLineText"
        anchors {
            fill: parent
            leftMargin: Type.groupSpacing; rightMargin: Type.groupSpacing; topMargin: Type.tight; bottomMargin: Type.tight
        }
        readOnly: true
        selectByMouse: true
        activeFocusOnTab: false
        textFormat: TextEdit.PlainText
        wrapMode: TextEdit.WrapAnywhere
        text: line.code
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
        color: Theme.textPrimary
        selectionColor: Theme.selectionFill
        selectedTextColor: Theme.selectedForeground
        Accessible.name: line.code
    }
}
