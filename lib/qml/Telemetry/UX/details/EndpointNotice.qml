// Why an action is off, with the way to turn it on: a routine state, in the
// neutral container, read out as an alert. It stands in the title row, or as a
// strip under the facts where the row has no room for it; beside a draft that
// waits, the row has the button alone and the status line has the words
// (DE-3). MIT.
import QtQuick
import QtQuick.Controls

Rectangle {
    id: notice
    objectName: "endpointRefusal"
    property string reason: ""
    property bool busy: false
    // In the title row: one line, at its own width.
    property bool inRow: false
    property bool buttonOnly: false
    signal allowed()
    signal focusFreed(bool shown)

    readonly property real naturalWidth: buttonOnly ? allow.implicitWidth
        : Type.groupSpacing + Math.ceil(textMetrics.advanceWidth) + 2 + Type.padding + allow.implicitWidth + Type.tight
    readonly property real stripHeight: Math.max(Type.controlHeight, words.implicitHeight + 2 * Type.tight)
    visible: reason.length > 0
    radius: Type.radius
    color: buttonOnly && inRow ? "transparent" : Theme.neutralContainer
    Accessible.role: Accessible.AlertMessage
    Accessible.name: reason
    TextMetrics { id: textMetrics; font: words.font; text: notice.reason }
    // No pictogram: a host that embeds this panel need not register the
    // library's C++ types (ToolIcon) for it.
    Label {
        id: words
        objectName: "endpointRefusalText"
        visible: !(notice.buttonOnly && notice.inRow)
        x: Type.groupSpacing
        width: Math.max(0, allow.x - Type.padding - x)
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        wrapMode: notice.inRow ? Text.NoWrap : Text.Wrap
        color: Theme.textPrimary
        text: notice.reason
    }
    ActionButton {
        id: allow
        objectName: "endpointAllowChanges"
        x: parent.width - width - (notice.buttonOnly && notice.inRow ? 0 : Type.tight)
        height: Type.controlHeight
        anchors.verticalCenter: parent.verticalCenter
        words: qsTr("Allow changes")
        flat: !(notice.buttonOnly && notice.inRow)
        enabled: !notice.busy
        onClicked: notice.allowed()
        onFocusFreed: shown => notice.focusFreed(shown)
    }
}
