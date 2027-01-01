// The folded log of TelemetryLogPanel: its newest event, or the last error that nobody has looked at, with how many
// came after it. A press opens the log there. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Telemetry.UX
import "FilesPanels.js" as Panels

Item {
    id: line
    property LogModel lines: null
    // The newest error somebody has had before their eyes.
    property real looked: 0
    property real timeWidth: 0
    // Little room is the words': the value by its own name, and no time beside what is newest.
    property bool brief: false
    signal pressed(real number)

    implicitHeight: Type.rowHeight

    Basic.ItemDelegate {
        id: event
        objectName: "logLast"
        readonly property var last: line.visible && line.lines ? line.lines.last : ({})
        // An older line that changes: an operation that fails after others have come.
        property int turn: 0
        Connections {
            target: line.visible ? line.lines : null
            function onDataChanged() { ++event.turn }
        }
        readonly property var error: {
            void last
            void turn
            return line.visible && line.lines ? line.lines.errorAfter(line.looked) : ({})
        }
        readonly property bool kept: error.number !== undefined
        readonly property var it: kept ? error : last
        readonly property int newer: kept ? error.newer : 0
        readonly property string time: it.timeText || ""

        anchors.fill: parent
        visible: !!line.lines && line.lines.count > 0
        focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        padding: 0
        leftPadding: Type.tight
        rightPadding: Type.padding
        background: Rectangle {
            radius: Type.radius
            color: event.down ? Theme.statePressed : event.hovered ? Theme.stateHover : "transparent"
            border.width: event.visualFocus ? 2 : 0
            border.color: Theme.focusRing
        }
        contentItem: RowLayout {
            spacing: Type.padding
            LogLine {
                readonly property bool timed: !line.brief || event.newer > 0
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                timeText: timed ? event.time : ""
                timeWidth: timed ? line.timeWidth : 0
                severity: event.it.severity || 0
                source: event.it.source || ""
                kind: line.brief ? "" : event.it.kind || ""
                path: line.brief ? (event.it.path || "").replace(/^.*[\/.]/, "") : event.it.path || ""
                values: event.it.values || ""
                words: event.it.text || ""
                narrow: true
            }
            Label {
                objectName: "logLastNewer"
                visible: event.newer > 0
                font.pointSize: Type.caption
                color: Theme.textMuted
                text: line.brief ? qsTr("+%L1").arg(event.newer) : qsTr("%L1 newer").arg(event.newer)
            }
        }
        onClicked: line.pressed(it.number)
        ToolTip.visible: hovered || visualFocus
        ToolTip.delay: 700
        ToolTip.text: newer > 0 ? qsTr("%1, not looked at yet; %L2 newer events. Open the log at this event").arg(time).arg(newer)
                                : qsTr("%1. Open the log at this event").arg(time)
        Accessible.role: Accessible.Button
        readonly property string said: qsTr("%1, %2").arg(it.source || "").arg(it.line || "")
        Accessible.name: newer > 0 ? Panels.fill(qsTr("An error nobody has looked at, %1: %2; %L3 newer events"), time, said, newer.toLocaleString(Qt.locale(), "f", 0))
                       : qsTr("The newest event, %1: %2").arg(time).arg(said)
    }
    Label {
        anchors { left: parent.left; leftMargin: Type.tight; right: parent.right; verticalCenter: parent.verticalCenter }
        visible: !event.visible
        font.pointSize: Type.caption
        color: Theme.textMuted
        elide: Text.ElideRight
        text: line.lines && line.lines.clearedCount > 0 ? qsTr("No events since %1").arg(line.lines.clearedText) : qsTr("No events yet")
    }
}
