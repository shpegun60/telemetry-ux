// Telemetry's dialog: this style's button row, so every dialog - a standard
// one as much as one with its own footer - has its buttons right-aligned at
// their own width, the accepting one in the accent; a raised surface with a
// hairline; the window dimmed behind a modal one. Without it a dialog took
// Basic's, whose buttons stretched and carried no accent.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

T.Dialog {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding,
                            implicitHeaderWidth,
                            implicitFooterWidth)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding
                             + (implicitHeaderHeight > 0 ? implicitHeaderHeight + spacing : 0)
                             + (implicitFooterHeight > 0 ? implicitFooterHeight + spacing : 0))

    padding: Type.groupSpacing

    background: Rectangle {
        color: Theme.surface
        border.color: Theme.outline
        border.width: 1
        radius: Type.radius
    }

    header: Basic.Label {
        text: control.title
        visible: parent?.parent === T.Overlay.overlay && control.title
        elide: Basic.Label.ElideRight
        font.weight: Type.headingWeight
        color: Theme.textPrimary
        padding: Type.groupSpacing
        bottomPadding: 0
    }

    footer: DialogButtonBox {
        visible: count > 0
    }

    T.Overlay.modal: Rectangle {
        color: Color.transparent("black", 0.45)
    }

    T.Overlay.modeless: Rectangle {
        color: Color.transparent("black", 0.12)
    }
}
