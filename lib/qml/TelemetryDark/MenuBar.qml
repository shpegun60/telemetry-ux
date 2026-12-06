// A compact menu bar: a row high, on the bar colour, with this style's items
// (Basic's own delegate would bring Basic's 40 px item back).
import QtQuick
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.MenuBar {
    delegate: MenuBarItem {}
    background: Rectangle {
        implicitHeight: Type.rowHeight
        color: Theme.surfaceBar
    }
}
