// Three dots that open a menu, for a panel too narrow for all of its pictograms. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.ToolButton {
    id: more
    property Menu menu: null
    implicitWidth: Type.controlHeight
    implicitHeight: Type.controlHeight
    padding: 0
    focusPolicy: Qt.TabFocus
    contentItem: Item {
        Row {
            anchors.centerIn: parent
            spacing: 3
            Repeater {
                model: 3
                Rectangle { width: 3; height: 3; radius: 1.5; color: Theme.textPrimary }
            }
        }
    }
    background: Rectangle {
        radius: Type.radius
        color: more.down || (more.menu && more.menu.visible) ? Theme.statePressed : more.hovered ? Theme.stateHover : "transparent"
        border.width: more.visualFocus ? 2 : 0
        border.color: Theme.focusRing
    }
    onClicked: menu.popup(more, 0, more.height)
    ToolTip.visible: (hovered || visualFocus) && !(menu && menu.visible)
    ToolTip.delay: 700
    ToolTip.text: text
    Accessible.role: Accessible.ButtonMenu
    Accessible.name: text
}
