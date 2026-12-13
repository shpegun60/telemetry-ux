// Telemetry's menu: as wide as its widest visible item, so an item with a
// check mark and a shortcut never runs into its shortcut. Otherwise the Basic
// menu: a list of items on the window colour, scrolling when taller than the
// window.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T
import QtQuick.Window
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

T.Menu {
    id: control
    // A window of its own: a long menu may run past the program's window (or
    // a small floating dock) instead of stopping at its edge.
    popupType: T.Popup.Window
    // Its checkable items are one of several: each shows a dot, not a check.
    property bool exclusive: false

    // Read again when an item appears, hides or changes its text.
    readonly property real widestItem: {
        let widest = 0
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.visible)
                widest = Math.max(widest, item.implicitWidth)
        }
        return widest
    }

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            widestItem + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    margins: 0
    overlap: 1
    // The first and the last item stand clear of the frame.
    topPadding: Type.tight
    bottomPadding: Type.tight

    delegate: MenuItem {}

    contentItem: ListView {
        implicitHeight: contentHeight
        model: control.contentModel
        interactive: Window.window ? contentHeight + control.topPadding + control.bottomPadding > Window.window.height
                                   : false
        clip: true
        currentIndex: control.currentIndex
        Basic.ScrollIndicator.vertical: Basic.ScrollIndicator {}
    }

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 40
        color: Theme.surface
        border.color: Theme.outlineVariant
    }

    T.Overlay.modal: Rectangle {
        color: Color.transparent(control.palette.shadow, 0.5)
    }
    T.Overlay.modeless: Rectangle {
        color: Color.transparent(control.palette.shadow, 0.12)
    }
}
