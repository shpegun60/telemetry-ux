// A menu's separator: one hairline in the separators' colour, with the
// spacing of the items around it. MIT.
import QtQuick
import QtQuick.Templates as T
import Telemetry.UX

T.MenuSeparator {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)
    padding: 0
    topPadding: Type.tight
    bottomPadding: Type.tight
    leftPadding: 1
    rightPadding: 1
    contentItem: Rectangle {
        implicitWidth: 188
        implicitHeight: 1
        color: Theme.outlineVariant
    }
}
