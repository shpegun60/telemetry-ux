// One line under the panel's first: a recording that stopped, what is left of a stop, a file being saved and how far, a
// file that is there. One sentence, with one link; it stays until its × or until it is no longer so. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Telemetry.UX

Rectangle {
    id: line
    property string said: ""
    // A second sentence that must not be missed.
    property string more: ""
    property string link: ""
    // Something is lost, or was not done.
    property bool failed: false
    // Something is not as it should be, and nothing more is lost by it: a sign, no red ground.
    property bool warns: false
    property bool closable: true
    // 0..1 while something is being done.
    property bool running: false
    property real progress: -1
    signal linkClicked()
    signal closed()
    // The link stands under the words where it would take a third of the line.
    readonly property bool narrow: width < 30 * Type.bodyPixels
    readonly property int barHeight: 3

    color: failed ? Theme.errorContainer : Theme.surface
    implicitHeight: Math.max(Type.rowHeight, column.implicitHeight) + 2 * Type.tight + (running ? barHeight : 0)

    RowLayout {
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: Type.padding; rightMargin: Type.tight }
        height: parent.height - (line.running ? line.barHeight : 0)
        spacing: Type.spacing
        ToolIcon {
            visible: line.failed || line.warns
            Layout.preferredWidth: Type.iconSize
            Layout.preferredHeight: Type.iconSize
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: Type.tight + 1
            name: line.failed ? "error" : "warning"
            color: line.failed ? Theme.error : Theme.warning
        }
        ColumnLayout {
            id: column
            spacing: 0
            Label {
                id: words
                objectName: "historyLineText"
                Layout.fillWidth: true
                text: line.more.length > 0 ? line.said + " " + line.more : line.said
                textFormat: Text.PlainText
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
                color: line.failed || line.warns ? Theme.textPrimary : Theme.textSecondary
            }
            LinkButton {
                objectName: "historyLineLinkBelow"
                visible: line.link.length > 0 && line.narrow
                Layout.leftMargin: -Type.tight
                font.pointSize: Type.caption
                tint: Theme.textPrimary
                text: line.link
                onClicked: line.linkClicked()
            }
        }
        LinkButton {
            objectName: "historyLineLink"
            visible: line.link.length > 0 && !line.narrow
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: Type.tight
            font.pointSize: Type.caption
            tint: Theme.textPrimary
            text: line.link
            onClicked: line.linkClicked()
        }
        Basic.ToolButton {
            id: cross
            objectName: "historyLineClose"
            visible: line.closable
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: Type.tight
            implicitWidth: Type.rowHeight
            implicitHeight: Type.rowHeight
            focusPolicy: Qt.TabFocus
            text: qsTr("Close")
            contentItem: Label {
                text: "×" // untranslated: a pictogram
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: Theme.textSecondary
            }
            background: Rectangle {
                radius: Type.radius
                color: cross.hovered ? Theme.stateHover : "transparent"
                border.width: cross.visualFocus ? 2 : 0
                border.color: Theme.focusRing
            }
            onClicked: line.closed()
            Accessible.name: text
        }
    }
    ProgressLine {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: line.running
        thickness: line.barHeight
        progress: line.progress
        running: line.running
        description: line.said
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text
}
