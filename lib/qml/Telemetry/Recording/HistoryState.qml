// Whether the program records now, in a word with its sign; the tip has the sentence. It stands at the end of the line
// and not beside the run: it is of now, and the run shown may be of last week. A Tab stop, for its tip is nowhere else
// where it is a sign alone. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

Item {
    id: state
    objectName: "historyState"
    // As HistoryNow has it; "" says nothing.
    property string kind: ""
    // The sign alone.
    property bool brief: false
    property string tip: ""
    readonly property bool bad: kind === "failed" || kind === "none"
    readonly property bool full: kind === "on" || kind === "other"
    readonly property string word: kind === "on" || kind === "part" ? qsTr("Recording")
                                 : bad || kind === "off" ? qsTr("Not recording")
                                 : kind === "away" ? qsTr("No device")
                                 : kind === "waits" ? qsTr("Starting")
                                 : kind === "other" ? qsTr("Another program records") : ""
    readonly property color tint: full ? Theme.info : bad ? Theme.error : kind === "part" ? Theme.warning : Theme.textSecondary
    // By the word and not by the row: one that is out of sight keeps the width it had.
    readonly property real sign: Type.iconSize + 2 * Type.tight
    readonly property real whole: sign + Type.spacing + Math.ceil(letters.advanceWidth)
    visible: kind.length > 0
    implicitWidth: brief ? sign : whole
    implicitHeight: Type.controlHeight
    activeFocusOnTab: true
    TextMetrics { id: letters; font.pointSize: Type.caption; text: state.word }
    Row {
        x: Type.tight
        anchors.verticalCenter: parent.verticalCenter
        spacing: Type.spacing
        Item {
            width: Type.iconSize
            height: Type.iconSize
            anchors.verticalCenter: parent.verticalCenter
            // A full ring while somebody writes, an empty one while nobody does.
            Rectangle {
                visible: !state.bad && state.kind !== "part"
                anchors.centerIn: parent
                width: Math.round(Type.bodyPixels * 0.68)
                height: width
                radius: width / 2
                color: state.full ? state.tint : "transparent"
                border.width: Math.max(1, Math.round(Type.bodyPixels / 9))
                border.color: state.tint
            }
            ToolIcon {
                visible: state.bad || state.kind === "part"
                anchors.fill: parent
                name: state.bad ? "error" : "warning"
                color: state.tint
            }
        }
        Label {
            objectName: "historyStateWord"
            visible: !state.brief
            anchors.verticalCenter: parent.verticalCenter
            text: state.word
            font.pointSize: Type.caption
            color: state.full || state.bad || state.kind === "part" ? Theme.textPrimary : Theme.textSecondary
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: state.activeFocus
        color: "transparent"
        radius: Type.radius
        border.width: 2
        border.color: Theme.focusRing
    }
    HoverHandler { id: over }
    ToolTip {
        objectName: "historyStateTip"
        visible: (over.hovered || state.activeFocus) && state.tip.length > 0
        delay: 500
        text: state.tip
        width: Math.min(implicitWidth, 24 * Type.bodyPixels)
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: word
    Accessible.description: tip
}
