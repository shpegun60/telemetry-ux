// An item of a row's menu (RowMenu). An item the row cannot have at all is
// not offered: no room, no stop for the arrow keys - a menu steps through
// hidden items otherwise, and Enter runs one nobody sees. An item it has but
// cannot use now stays, disabled. MIT.
import QtQuick
import QtQuick.Controls

MenuItem {
    // Whether this kind of row has the action.
    property bool offered: true
    // Whether it can be done now.
    property bool able: true

    visible: offered
    enabled: offered && able
    height: offered ? implicitHeight : 0
    activeFocusOnTab: offered
}
