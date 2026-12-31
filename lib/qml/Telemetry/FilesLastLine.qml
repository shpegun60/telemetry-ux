// The folded list's one line: what is downloaded, else what went wrong with Try again, else what was saved last. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Telemetry
import Telemetry.UX

RowLayout {
    id: line
    property TelemetryFiles files: null
    readonly property bool listFailed: !!files && files.available && !now.runs && files.problem.length > 0
    signal pressed()
    spacing: Type.padding
    FilesNow { id: now; files: line.files }

    Basic.AbstractButton {
        id: button
        objectName: "filesLast"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: Type.controlHeight
        leftPadding: Type.tight
        rightPadding: Type.tight
        focusPolicy: Qt.StrongFocus
        onClicked: line.pressed()
        Keys.onReturnPressed: line.pressed()
        Keys.onEnterPressed: line.pressed()
        text: !line.files ? "" : !line.files.available ? (line.files.problem.length > 0 ? line.files.problem : qsTr("Not connected"))
            : now.runs ? (now.more > 0 ? qsTr("%1, and %L2 more").arg(now.name).arg(now.more) : now.name)
            : now.failed ? qsTr("%1: %2").arg(now.name).arg(now.reason)
            : line.listFailed ? line.files.problem
            : now.saved ? (now.up ? qsTr("%1 written") : qsTr("%1 saved")).arg(now.name) : ""
        Accessible.name: now.percent >= 0 ? qsTr("%1, %L2 percent").arg(text).arg(now.percent) : text
        ToolTip.visible: (hovered || visualFocus) && words.truncated
        ToolTip.delay: 700
        ToolTip.text: text
        background: Rectangle {
            radius: Type.radius
            color: button.down ? Theme.statePressed : button.hovered && button.text.length > 0 ? Theme.stateHover : "transparent"
            border.width: button.visualFocus ? 2 : 0
            border.color: Theme.focusRing
        }
        contentItem: RowLayout {
            spacing: Type.padding
            ToolIcon {
                visible: now.runs || now.failed
                Layout.preferredWidth: Type.iconSize
                Layout.preferredHeight: Type.iconSize
                name: now.failed ? "error" : now.up ? "upload" : "download"
                color: now.failed ? Theme.error : Theme.textSecondary
                Accessible.ignored: true
            }
            Label {
                id: words
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.maximumWidth: Math.ceil(implicitWidth)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: now.runs || now.failed ? Theme.textPrimary : Theme.textSecondary
                text: button.text
            }
            // Gone at once when it has ended: the line itself stays for a moment, and the reason stands in its place.
            Loader {
                active: now.runs
                visible: active
                Layout.fillWidth: true
                Layout.minimumWidth: Type.sectionSpacing * 2
                Layout.maximumWidth: 15 * Type.bodyPixels
                sourceComponent: ProgressLine {
                    thickness: 4
                    progress: now.percent < 0 ? -1 : now.percent / 100
                    running: now.runs
                }
            }
            Label {
                visible: now.percent >= 0
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: qsTr("%L1 %").arg(now.percent)
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
        }
    }
    LinkButton {
        objectName: "filesLastAgain"
        visible: now.failed && !!line.files && line.files.available && (!now.up || line.files.writes)
        Layout.rightMargin: Type.tight
        text: now.up ? qsTr("Write again…") : qsTr("Try again")
        Accessible.name: (now.up ? qsTr("Write %1 to the device again") : qsTr("Try %1 again")).arg(now.name)
        onClicked: now.up ? line.files.writeAgain(now.id) : line.files.transfers.retry(now.row)
    }
}
