// A compact menu bar item: a row high, the title with a little room.
import QtQuick
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.MenuBarItem {
    implicitHeight: Math.max(Type.rowHeight, implicitContentHeight + topPadding + bottomPadding)
    padding: Type.tight
    leftPadding: Type.padding + Type.tight
    rightPadding: Type.padding + Type.tight
}
