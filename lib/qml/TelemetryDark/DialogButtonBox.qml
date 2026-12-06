// A compact dialog button row: right-aligned buttons at their own width (at
// least 2.5 controls, this style's Button), a control high, following the zoom.
// Basic's delegate made its own Basic buttons and stretched a lone one across
// half the dialog.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.DialogButtonBox {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)
    contentWidth: (contentItem as ListView)?.contentWidth ?? 0
    spacing: Type.spacing
    padding: Type.padding
    alignment: Qt.AlignRight
    delegate: Button {}
    contentItem: ListView {
        implicitWidth: contentWidth
        implicitHeight: Type.controlHeight
        model: control.contentModel
        spacing: control.spacing
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        snapMode: ListView.SnapToItem
    }
    // Nothing of its own: the dialog's surface, hairline and corners show.
    background: Item {}
}
