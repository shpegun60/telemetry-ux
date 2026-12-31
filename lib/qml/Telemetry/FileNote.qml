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
    readonly property bool beside: width > said.implicitWidth + flow.wanted + 4 * Type.padding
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
        Label {
            id: said
            objectName: "fileNoteWords"
            Layout.fillWidth: !note.beside
            Layout.minimumHeight: Type.rowHeight
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: note.words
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
