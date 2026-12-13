// A line between two sections of a row's menu (RowMenu), which says whether
// both have something on show. MIT.
import QtQuick
import QtQuick.Controls

MenuSeparator {
    property bool offered: false
    visible: offered
    height: offered ? implicitHeight : 0
}
