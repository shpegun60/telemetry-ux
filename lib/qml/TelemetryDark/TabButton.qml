// Telemetry's own compact tab style: one control-high row, caption type, the
// current tab in DemiBold. A dock's current tab is marked by its fill; a
// document's tab (`documentTab`, the Viewer's files) has no fill and no frame,
// its current one marked by a 2 px accent line - the one accent line on the
// screen, so the files read apart from the dock's tabs above them.
//
// A title ending in a count ("Problems 2") shows the count muted and in the
// regular weight: the name says what the tab is, the count how much is in it.
// The tab is as wide as its title in DemiBold whether current or not, so
// choosing a tab never moves its neighbours.
import QtQuick
import Telemetry.UX
import QtQuick.Templates as T

T.TabButton {
    id: tab
    property bool documentTab: false
    // Muted after the name: what tells two tabs of one name apart (a folder).
    property string suffix: ""
    // "Problems 2" -> "Problems" and "2"; a title without a count is all name.
    readonly property var parts: {
        if (tab.suffix.length > 0)
            return [tab.text, tab.suffix]
        // A file's name may end in a number ("log 2"): only a dock's title has a count.
        if (tab.documentTab)
            return [tab.text, ""]
        const found = /^(.*\S)\s+(\d[\d.,]*)$/.exec(tab.text)
        return found ? [found[1], found[2]] : [tab.text, ""]
    }
    // As wide as the text and the paddings (a close button's room included),
    // from 3 to 10 control heights: a name is cut only when there is no room.
    // The name and the count each take whole pixels, so each is rounded up by itself.
    implicitWidth: Math.min(Type.controlHeight * 10,
                            Math.max(Type.controlHeight * 3,
                                     Math.ceil(widest.implicitWidth) + (parts[1].length > 0 ? gap + Math.ceil(count.implicitWidth) : 0)
                                     + leftPadding + rightPadding))
    implicitHeight: Type.controlHeight
    leftPadding: Type.groupSpacing
    rightPadding: Type.groupSpacing
    topPadding: 0
    bottomPadding: 0
    font.pointSize: Type.caption
    font.weight: checked ? Font.DemiBold : Font.Normal
    readonly property real gap: Math.round(Type.bodyPixels * 0.35)
    // The name as it is drawn when the tab is the current one: measured by the element that draws it.
    Text { id: widest; visible: false; font.pointSize: Type.caption; font.weight: Font.DemiBold; text: tab.parts[0] }
    readonly property color nameColor: !tab.enabled ? Theme.textDisabled : tab.checked ? Theme.textPrimary : Theme.textSecondary
    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width)
            spacing: tab.gap
            Text {
                id: label
                width: Math.min(implicitWidth, row.parent.width - (count.visible ? count.width + row.spacing : 0))
                anchors.verticalCenter: parent.verticalCenter
                text: tab.parts[0]
                font: tab.font
                color: tab.nameColor
                elide: Text.ElideRight
            }
            Text {
                id: count
                objectName: "tabCount"
                visible: tab.parts[1].length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: tab.parts[1]
                font.pointSize: Type.caption
                // Muted on the bar, secondary on the current tab's fill, where
                // the muted text falls to 4.1:1.
                color: !tab.enabled ? Theme.textDisabled : tab.checked ? Theme.textSecondary : Theme.textMuted
            }
        }
    }
    background: Rectangle {
        color: tab.documentTab ? (tab.hovered && !tab.checked ? Theme.stateHover : "transparent")
             : tab.checked ? Theme.buttonFill : tab.hovered ? Theme.stateHover : Theme.surfaceBar
        border.color: tab.visualFocus ? Theme.focusRing : Theme.outlineVariant
        border.width: tab.documentTab && !tab.visualFocus ? 0 : 1
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 2
            color: Theme.accent
            visible: tab.checked && tab.documentTab
        }
    }
}
