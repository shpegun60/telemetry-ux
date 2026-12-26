// One event in the list of TelemetryLogPanel: the day over it where it is another one than the
// row's above, and its line, which opens where it is the current one. The day is a part of the row, so
// it never lies over another. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

FocusScope {
    id: row
    required property int index
    // The roles through the model: an ItemDelegate has a text of its own.
    required property var model
    readonly property LogList list: ListView.view as LogList
    readonly property bool isCurrent: ListView.isCurrentItem
    readonly property string day: {
        void list.turn
        return list.shown.dayOver(index)
    }
    signal menuAsked(Item over, real x, real y)

    // Kept for another event, it is not on show, and a screen reader does not find it.
    property bool kept: false
    ListView.onPooled: kept = true
    ListView.onReused: kept = false
    visible: !kept

    width: ListView.view ? ListView.view.width : 0
    height: heading.height + entry.height

    // An error that has been before somebody's eyes is not kept on the folded line. By its number, for the
    // same row shows one event after another.
    readonly property real seen: !kept && model.severity >= 2 && list.watched && y + height > list.contentY && y < list.contentY + list.height
                                 ? model.number : 0
    onSeenChanged: list.sawError(seen)
    Component.onCompleted: list.sawError(seen)

    Item {
        id: heading
        objectName: "logDay"
        width: parent.width
        height: row.day.length > 0 ? Type.rowHeight : 0
        visible: height > 0
        Accessible.role: Accessible.Heading
        Accessible.name: dayName.text
        Label {
            id: dayName
            objectName: "logDayName"
            anchors { left: parent.left; leftMargin: Type.padding; bottom: parent.bottom; bottomMargin: Type.tight }
            font.pointSize: Type.caption
            font.weight: Type.headingWeight
            color: Theme.textSecondary
            text: row.day.length > 0 ? new Date(row.day + "T00:00:00").toLocaleDateString(Qt.locale(), Locale.LongFormat) : ""
        }
        Rectangle {
            anchors {
                left: dayName.right; leftMargin: Type.groupSpacing
                right: parent.right; rightMargin: Type.padding
                verticalCenter: dayName.verticalCenter
            }
            height: 1
            color: Theme.outlineVariant
        }
    }

    ItemDelegate {
        id: entry
        objectName: "logRow"
        readonly property int index: row.index
        readonly property var model: row.model
        readonly property bool isCurrent: row.isCurrent
        // It has a list, which it opens.
        readonly property bool grouped: row.model.detail.length > 0
        // Its words end before the button that counts the new events, not under it.
        readonly property bool besideNewer: row.list.newerHeight > 0 && row.y + y < row.list.contentY + row.list.newerHeight
                                            && row.y + y + height > row.list.contentY
        readonly property real edge: Type.padding + (besideNewer ? row.list.newerWidth + Type.groupSpacing : 0)

        focus: true
        y: heading.height
        width: parent.width
        height: row.isCurrent ? Math.max(Type.rowHeight, line.implicitHeight + topPadding + bottomPadding) : Type.rowHeight
        highlighted: row.isCurrent
        leftPadding: Type.padding
        rightPadding: edge + (grouped ? Type.iconSize + Type.spacing : 0)
        topPadding: 2
        bottomPadding: 2
        background: Rectangle {
            color: entry.highlighted ? (row.list.activeFocus ? Theme.stateSelected : Theme.stateSelectedInactive)
                 : entry.hovered ? Theme.stateHover : "transparent"
            // The keys are in the list and no event is open: Down opens this one.
            border.width: row.index === 0 && row.list.activeFocus && row.list.currentIndex < 0 ? 2 : 0
            border.color: Theme.focusRing
        }
        Accessible.name: grouped && !row.isCurrent ? qsTr("%1, with a list").arg(line.spoken) : line.spoken
        contentItem: LogLine {
            id: line
            timeText: row.model.timeText
            severity: row.model.severity
            source: row.model.source
            kind: row.model.kind
            path: row.model.path
            values: row.model.values
            words: row.model.text
            detail: row.model.detail
            expanded: row.isCurrent
            narrow: row.list.narrow
            highlighted: entry.highlighted
            focused: row.list.activeFocus
            timeWidth: row.list.timeWidth
            sourceWidth: row.list.sourceWidth
        }
        Chevron {
            objectName: "logRowChevron"
            visible: entry.grouped
            x: entry.width - entry.edge - width
            y: Math.round((Type.rowHeight - height) / 2)
            open: row.isCurrent
            color: line.secondaryColor
        }
        onClicked: {
            row.list.choose(row.index)
            row.list.forceActiveFocus()
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: point => {
                row.list.choose(row.index)
                row.menuAsked(entry, point.position.x, point.position.y)
            }
        }
    }
}
