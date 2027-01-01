// A tab of a file that is open: its name, muted after it what tells it from another of that name or how far it is, and its
// cross. The one in front has the one accent line of the panel. Its own type and no style's, so the panel looks the same
// in every program; and no TabBar around it, which would keep a number of its own for the tab in front. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import Telemetry.UX

T.AbstractButton {
    id: tab
    property bool front: false
    // What its sentences call it, for whoever hears them.
    property string spoken: text
    property string suffix: ""
    // It says that something went wrong.
    property bool alarming: false
    // A line along its edge while it is read.
    property bool reading: false
    property bool closable: true
    property string tip: ""
    signal closeAsked()
    signal menuAsked(real x, real y)

    readonly property real gap: Math.round(Type.bodyPixels * 0.35)
    // As wide as its name in the heading's weight, whether it is in front or not: nothing moves when another is chosen.
    // The two texts each take whole pixels, so each is rounded up by itself.
    implicitWidth: Math.min(Type.controlHeight * 11, Math.max(Type.controlHeight * 2.5,
        Math.ceil(widest.implicitWidth) + (suffix.length > 0 ? gap + Math.ceil(after.implicitWidth) : 0) + leftPadding + rightPadding))
    implicitHeight: Type.controlHeight
    leftPadding: Type.groupSpacing
    rightPadding: closable ? cross.width + Type.tight + Type.spacing : Type.groupSpacing
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    // One stop for all tabs, the one in front; the arrows move among them.
    activeFocusOnTab: front || activeFocus
    font.pointSize: Type.caption
    font.weight: front ? Font.DemiBold : Font.Normal
    Accessible.role: Accessible.PageTab
    Accessible.name: text
    Accessible.selected: front
    ToolTip.visible: tip.length > 0 && ((hovered && !cross.hovered) || activeFocus)
    ToolTip.delay: 700
    ToolTip.text: tip

    Text { id: widest; visible: false; font.pointSize: Type.caption; font.weight: Font.DemiBold; text: tab.text; textFormat: Text.PlainText }
    contentItem: Item {
        Text {
            id: label
            objectName: "fileTabName"
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: Math.min(Math.ceil(implicitWidth), parent.width - (after.visible ? after.width + tab.gap : 0))
            text: tab.text
            textFormat: Text.PlainText
            font: tab.font
            color: tab.front ? Theme.textPrimary : Theme.textSecondary
            elide: Text.ElideRight
        }
        Text {
            id: after
            objectName: "fileTabSuffix"
            visible: tab.suffix.length > 0
            anchors { left: label.right; leftMargin: tab.gap; verticalCenter: parent.verticalCenter }
            text: tab.suffix
            textFormat: Text.PlainText
            font.pointSize: Type.caption
            color: tab.alarming ? Theme.error : tab.front ? Theme.textSecondary : Theme.textMuted
        }
    }
    background: Rectangle {
        color: tab.hovered && !tab.front ? Theme.stateHover : "transparent"
        border.width: tab.activeFocus ? 2 : 0
        border.color: Theme.focusRing
        Rectangle {
            objectName: "fileTabMark"
            visible: tab.front
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 2
            color: Theme.accent
        }
        Rectangle {
            visible: tab.reading
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 2
            color: Theme.info
        }
    }
    T.AbstractButton {
        id: cross
        objectName: "fileTabClose"
        visible: tab.closable
        anchors { right: parent.right; rightMargin: Type.tight; verticalCenter: parent.verticalCenter }
        width: Math.round(Type.controlHeight * 0.75)
        height: width
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        opacity: tab.front || tab.hovered || hovered ? 1 : 0
        contentItem: Text {
            text: "×"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pointSize: Type.body
            color: cross.hovered ? Theme.textPrimary : Theme.textSecondary
        }
        background: Rectangle { radius: Type.radius; color: cross.down ? Theme.statePressed : cross.hovered ? Theme.stateHover : "transparent" }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Close %1").arg(tab.spoken)
        onClicked: tab.closeAsked()
    }
    TapHandler { acceptedButtons: Qt.MiddleButton; enabled: tab.closable; onTapped: tab.closeAsked() }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: point => tab.menuAsked(point.position.x, point.position.y) }
}
