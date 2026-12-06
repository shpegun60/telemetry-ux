// A menu item: its name on the left, its shortcut on the right in the muted
// caption colour whether it comes from an Action or follows a tab in the text
// ("Copy\tCtrl+C"), so every menu shows its keys alike. A checkable item of
// an exclusive group (a perspective) shows a dot; any other checked item a
// check mark. MIT.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T
import Telemetry.UX

T.MenuItem {
    id: control

    readonly property int tabAt: text.indexOf("\t")
    // A menu with any checkable item keeps the check column on every item, so
    // their texts line up, as in a desktop menu.
    readonly property bool checkColumn: {
        const owner = control.menu
        if (!owner)
            return control.checkable
        for (let i = 0; i < owner.count; ++i) {
            const item = owner.itemAt(i)
            if (item && item.checkable && item.visible)
                return true
        }
        return false
    }
    readonly property string label: tabAt < 0 ? text : text.substring(0, tabAt)
    // The Action's keys in the platform's words; never registered here (the
    // Action owns the shortcut), only read.
    Shortcut {
        id: actionKeys
        enabled: false
        // All the keys a standard shortcut stands for; the first is shown.
        sequences: control.action && control.action.shortcut !== undefined ? [control.action.shortcut] : []
    }
    // "Ctrl++" and "Ctrl+-" read as typos: the keys are named.
    readonly property string shortcutText: {
        const keys = control.tabAt >= 0 ? control.text.substring(control.tabAt + 1)
                   : control.action ? actionKeys.nativeText : ""
        return keys.replace(/\+\+$/, "+Plus").replace(/\+-$/, "+Minus")
    }
    // One of several (its menu says so: the perspectives).
    readonly property bool exclusive: !!control.menu && control.menu.exclusive === true

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    padding: Type.spacing
    spacing: Type.spacing
    leftPadding: 12 + (control.checkColumn ? 20 : 0)
    rightPadding: 12 + (control.subMenu ? 20 : 0)

    Accessible.name: label.replace(/&(?!&)/g, "")
    Binding {
        target: control.Accessible
        property: "description"
        when: control.shortcutText.length > 0
        value: control.shortcutText
    }

    contentItem: Item {
        implicitWidth: name.implicitWidth + (control.shortcutText.length > 0 ? 32 + keys.implicitWidth : 0)
        implicitHeight: Math.max(name.implicitHeight, keys.implicitHeight)

        // The name with its mnemonic; the keys are drawn beside it, not by it.
        IconLabel {
            id: name
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: control.spacing
            mirrored: control.mirrored
            display: control.display
            alignment: Qt.AlignLeft
            icon: control.icon
            text: control.label
            font: control.font
            color: control.enabled ? Theme.textPrimary : Theme.textDisabled
        }
        Text {
            id: keys
            objectName: "menuItemKeys"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: control.shortcutText.length > 0
            text: control.shortcutText
            font.pointSize: Type.caption
            color: control.enabled ? Theme.textMuted : Theme.textDisabled
        }
    }

    indicator: Item {
        x: 12
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: 12
        implicitHeight: 12
        visible: control.checked
        // One of several (a perspective): a dot, as a radio button has.
        Rectangle {
            anchors.centerIn: parent
            width: 6
            height: 6
            radius: 3
            visible: control.exclusive
            color: control.enabled ? Theme.textPrimary : Theme.textDisabled
        }
        Text {
            anchors.centerIn: parent
            visible: !control.exclusive
            text: "✓"
            font: control.font
            color: control.enabled ? Theme.textPrimary : Theme.textDisabled
        }
    }

    arrow: Text {
        x: control.width - width - 12
        y: control.topPadding + (control.availableHeight - height) / 2
        visible: control.subMenu
        text: "›"
        font: control.font
        color: control.enabled ? Theme.textSecondary : Theme.textDisabled
    }

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: Type.rowHeight
        x: 1
        y: 1
        width: control.width - 2
        height: control.height - 2
        color: control.down ? Theme.statePressed : control.highlighted ? Theme.stateHover : "transparent"
    }
}
