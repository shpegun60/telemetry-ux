// The panel of a recording with nothing to draw: why, and what will come. MIT.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Item {
    id: empty
    objectName: "historyEmpty"
    property string words: ""
    property string more: ""
    // Values by their names, six at the most: what the device has not.
    property var names: []
    // Lines of a program, to be marked and copied.
    property string code: ""

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Type.sectionSpacing, 34 * Type.bodyPixels)
        spacing: Type.padding
        Label {
            objectName: "historyEmptyText"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textSecondary
            text: empty.words
        }
        Column {
            visible: empty.names.length > 0
            Layout.alignment: Qt.AlignHCenter
            Repeater {
                model: empty.names.slice(0, 6)
                Label {
                    required property string modelData
                    objectName: "historyMissed"
                    width: Math.min(implicitWidth, column.width)
                    text: modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    color: Theme.textPrimary
                }
            }
            Label {
                visible: empty.names.length > 6
                text: qsTr("and %1 more").arg(empty.names.length - 6)
                font.pointSize: Type.caption
                color: Theme.textSecondary
            }
        }
        Rectangle {
            visible: empty.code.length > 0
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: column.width
            implicitWidth: lines.implicitWidth + 2 * Type.groupSpacing
            implicitHeight: lines.implicitHeight + 2 * Type.tight
            radius: Type.radius
            color: Theme.surface
            border.color: Theme.outlineVariant
            TextEdit {
                id: lines
                objectName: "historyCode"
                anchors { fill: parent; leftMargin: Type.groupSpacing; rightMargin: Type.groupSpacing; topMargin: Type.tight; bottomMargin: Type.tight }
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: empty.code
                font.family: Type.fixedFamily
                font.pointSize: Type.caption
                color: Theme.textPrimary
                selectionColor: Theme.selectionFill
                selectedTextColor: Theme.selectedForeground
                Accessible.name: qsTr("Lines for the program")
            }
        }
        Label {
            objectName: "historyEmptyMore"
            visible: text.length > 0
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            font.pointSize: Type.caption
            color: Theme.textMuted
            text: empty.more
        }
    }
}
