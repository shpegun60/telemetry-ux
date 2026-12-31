// The one line on top of a panel of a program's window: its name, which folds it, how much is in it, and its
// tools. Without a name - a tab or a dock says it - there is no fold and no fill: the line is
// then the panel's own first line. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Rectangle {
    id: header
    property string title: ""
    property string countText: ""
    // The widest counts there can be, whole and in short: what stands where is a matter of the panel's
    // width alone, and nothing jumps while a filter is typed.
    property string countMost: ""
    property string countLeast: ""
    property bool open: true
    // Without it the name is a name alone.
    property bool foldable: true
    default property alias tools: row.data
    signal foldRequested()

    readonly property bool titled: title.length > 0
    // FoldTitle with the title and no count yet; not its own width, which follows the count of now.
    readonly property real name: titled ? Type.iconSize + Math.ceil(called.advanceWidth) + 4 * Type.tight + Type.spacing : 0
    // What the name takes with the one count and with the other.
    readonly property real lead: name + Math.ceil(most.advanceWidth) + Type.padding
    readonly property real leadLeast: name + Math.ceil(least.advanceWidth) + Type.padding
    TextMetrics { id: called; font.pointSize: Type.body; font.weight: Type.headingWeight; text: header.title }
    TextMetrics { id: most; font.pointSize: Type.caption; text: header.countMost }
    TextMetrics { id: least; font.pointSize: Type.caption; text: header.countLeast }

    color: titled ? Theme.surfaceBar : "transparent"
    // A program in another style has taller fields.
    implicitHeight: Math.max(Type.controlHeight, row.implicitHeight) + 2 * Type.tight + 1

    RowLayout {
        id: row
        anchors {
            left: parent.left; leftMargin: header.titled ? Type.tight : Type.padding
            right: parent.right; rightMargin: Type.tight
            top: parent.top; topMargin: Type.tight
            bottom: parent.bottom; bottomMargin: Type.tight + 1
        }
        spacing: Type.padding
        FoldTitle {
            id: fold
            objectName: "panelFold"
            visible: header.titled && header.foldable
            text: header.title
            countText: header.countText
            checked: header.open
            Layout.minimumWidth: implicitWidth
            onClicked: {
                header.foldRequested()
                checked = Qt.binding(() => header.open)
            }
            ToolTip.visible: hovered || visualFocus
            ToolTip.delay: 700
            ToolTip.text: header.open ? qsTr("Fold %1 to one line").arg(header.title) : qsTr("Open %1").arg(header.title)
        }
        Label {
            objectName: "panelName"
            visible: header.titled && !header.foldable
            Layout.leftMargin: Type.spacing
            Layout.minimumWidth: implicitWidth
            text: header.title
            font.weight: Type.headingWeight
            color: Theme.textPrimary
        }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.outlineVariant
    }
}
