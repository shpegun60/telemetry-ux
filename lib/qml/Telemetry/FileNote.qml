// One line over a file's view, with what can be done about it. It wraps where there is no room. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Rectangle {
    id: note
    property string words: ""
    // Each { text, name, run }.
    property var links: []
    // 1 is a warning, 2 an error: its sign stands before the words.
    property int severity: 0
    readonly property bool beside: width > said.implicitWidth + flow.wanted + 4 * Type.padding + (sign.visible ? sign.width + line.spacing : 0)
    color: Theme.surface
    implicitHeight: grid.implicitHeight + 2 * Type.tight
    GridLayout {
        id: grid
        anchors {
            left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
            leftMargin: Type.padding; rightMargin: Type.padding
        }
        columns: note.beside ? 2 : 1
        columnSpacing: Type.padding
        rowSpacing: 0
        RowLayout {
            id: line
            Layout.fillWidth: !note.beside
            spacing: Type.tight
            ToolIcon {
                id: sign
                objectName: "fileNoteSign"
                visible: note.severity > 0
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: Type.iconSize
                Layout.preferredHeight: Type.rowHeight
                name: note.severity >= 2 ? "error" : "warning"
                color: note.severity >= 2 ? Theme.error : Theme.warning
                Accessible.name: note.severity >= 2 ? qsTr("Error") : qsTr("Warning")
            }
            Label {
                id: said
                objectName: "fileNoteWords"
                Layout.fillWidth: true
                Layout.minimumHeight: Type.rowHeight
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pointSize: Type.caption
                color: note.severity > 0 ? Theme.textPrimary : Theme.textSecondary
                text: note.words
            }
        }
        Flow {
            id: flow
            Layout.fillWidth: true
            Layout.leftMargin: note.beside ? 0 : -Type.tight
            // All in one line.
            readonly property real wanted: { let sum = 0; for (const each of children) sum += each.implicitWidth ? each.implicitWidth + spacing : 0; return Math.ceil(sum) }
            Layout.preferredWidth: wanted
            spacing: Type.padding
            Repeater {
                model: note.links
                LinkButton {
                    required property var modelData
                    objectName: modelData.name
                    text: modelData.text
                    font.pointSize: Type.caption
                    tint: Theme.textPrimary
                    onClicked: modelData.run()
                }
            }
        }
    }
}
