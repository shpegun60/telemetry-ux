// The events of TelemetryLogPanel, the newest on top.
//
// - It follows the newest until a person scrolls away or opens an event further down. What is being read then stays
//   where it is, and a button on top counts what came; Home, that button or the top row follow again.
// - The event that is open keeps its place while the filter lets it, comes back in the middle when it does again, and
//   gives its place to no other. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

ListView {
    id: list
    property LogFilterModel shown: null
    property bool narrow: false
    property bool takesUndoKey: true
    property real timeWidth: 0
    property real sourceWidth: 0
    // It is before somebody's eyes, open and on show.
    property bool watched: false

    // The newest error somebody has had before their eyes; and the newest event that was counted.
    property real looked: 0
    property real counted: 0
    property bool follow: true
    // What came while it did not follow, and how bad the worst of it.
    property int unseen: 0
    property int unseenSeverity: 0
    // Moves with every change of the rows: the days over them are asked for again.
    property int turn: 0
    // The event that is open, also while the filter hides it: a row is found by it again, whatever the rows did.
    property real openNumber: 0
    readonly property int newerWidth: newer.visible ? newer.width : 0
    readonly property int newerHeight: newer.visible ? newer.y + newer.height : 0

    signal menuAsked(Item over, real x, real y)
    signal copyAsked()
    signal copyPathAsked()
    signal undoAsked()

    // An error that has been in view is not kept on the folded line. Looked for once all is in its place: a row
    // that is just made stands at the top for a moment.
    function lookLater() { Qt.callLater(look) }
    function look() {
        if (!watched || count === 0)
            return
        const last = indexAt(0, contentY + height - 1)
        for (let row = Math.max(0, indexAt(0, contentY)); row < count && (last < 0 || row <= last); ++row) {
            const item = itemAtIndex(row)
            if (!item)
                break
            // The first of them is the newest.
            if (item.severity >= 2) {
                looked = Math.max(looked, item.model.number)
                break
            }
        }
    }
    onWatchedChanged: lookLater()
    onHeightChanged: lookLater()
    onContentHeightChanged: lookLater()
    onTurnChanged: lookLater()
    // With the log it has now: nothing of it is news, and nothing is open.
    function begin() {
        looked = 0
        counted = newestNumber()
        openRow(-1)
        toTop()
    }
    function newestNumber() { return shown && shown.log ? shown.log.last.number || 0 : 0 }
    function atTop() { return contentY <= originY + 1 }
    function toTop() {
        positionViewAtBeginning()
        contentY = originY
        follow = true
        unseen = 0
    }
    function openRow(row) {
        // What has come is counted as it was before the hand moved the list.
        keeper.settle()
        openNumber = row >= 0 && row < count ? shown.numberAt(row) : 0
        currentIndex = openNumber > 0 ? row : -1
    }
    // A ListView gives the place of a row that goes to its neighbour: the open event gives it to nobody.
    function findOpen() {
        const row = openNumber > 0 ? shown.rowOf(openNumber) : -1
        if (currentIndex !== row)
            currentIndex = row
        return row
    }
    // The newest is chosen, and the list goes on with what comes.
    function toNewest() {
        openRow(0)
        toTop()
    }
    // Chosen by hand: the top one goes on following, another stays where it is.
    function choose(row) {
        openRow(Math.max(0, Math.min(count - 1, row)))
        if (currentIndex === 0)
            positionViewAtBeginning()
        follow = currentIndex === 0 && atTop()
    }
    // From the filter into what it found.
    function enter() {
        forceActiveFocus()
        if (currentIndex < 0 && count > 0)
            choose(0)
    }
    // Another filter: the open event is in the middle, where it is let in.
    function refilter() {
        forceLayout()
        const row = findOpen()
        unseen = 0
        if (row > 0) {
            follow = false
            positionViewAtIndex(row, ListView.Center)
        } else {
            toTop()
        }
    }
    function openAt(row) {
        forceLayout()
        openRow(row)
        positionViewAtIndex(row, ListView.Center)
        follow = row === 0
        unseen = 0
        forceActiveFocus()
    }

    clip: true
    model: shown
    // With a thousand events a second a turn of the window is under a millisecond, and thirteen where
    // each row is made anew.
    reuseItems: true
    activeFocusOnTab: true
    // The keys are answered below: a row chosen by them stops the list, the top one does not.
    keyNavigationEnabled: false
    boundsBehavior: Flickable.StopAtBounds
    // The end of two thousand rows is there at once; by itself a ListView crawls to it.
    highlightMoveDuration: 0
    currentIndex: -1
    ScrollBar.vertical: ScrollBar { id: bar; objectName: "logScroll" }
    Accessible.role: Accessible.List

    onContentYChanged: {
        lookLater()
        if (atTop())
            unseen = 0
        if (moving || bar.pressed)
            follow = atTop()
    }
    onMovementEnded: follow = atTop()
    // Folded away it is not laid out: what came meanwhile stands above what is in view.
    onVisibleChanged: if (visible && follow) Qt.callLater(toTop)

    // The rows are laid out once all that came is in, never inside the model's own signal: a ListView
    // would read them twice.
    Connections {
        id: keeper
        target: list.shown
        property real held: 0
        property bool holding: false
        property bool asked: false
        function onRowsAboutToBeInserted(parent, first, last) {
            if (first !== 0 || asked)
                return
            // At the top the list shows what comes, and only an event that is open further down keeps
            // it back. Scrolled away, a ListView stays where it is by itself.
            holding = !list.follow && !!list.currentItem && list.contentHeight >= list.height && list.atTop()
            held = holding ? list.currentItem.y - list.contentY : 0
        }
        function onRowsInserted(parent, first, last) {
            ++list.turn
            if (first !== 0 || asked)
                return
            asked = true
            Qt.callLater(settle)
        }
        function onRowsRemoved() {
            ++list.turn
            Qt.callLater(list.findOpen)
        }
        function onLayoutChanged() { ++list.turn }
        function onFilterChanged() { list.refilter() }
        function onLogChanged() { list.begin() }
        function onModelReset() {
            ++list.turn
            list.unseen = 0
        }
        function settle() {
            if (!asked)
                return
            list.forceLayout()
            list.findOpen()
            if (holding && list.currentItem)
                list.contentY = list.currentItem.y - held
            else if (list.follow && !list.atTop())
                list.toTop()
            // Only what has arrived: a row that the filter lets in again is no news.
            const news = list.shown.after(list.counted)
            if (!list.atTop() && news.count > 0) {
                list.unseenSeverity = list.unseen > 0 ? Math.max(list.unseenSeverity, news.worst) : news.worst
                list.unseen += news.count
            }
            list.counted = Math.max(list.counted, list.newestNumber())
            holding = false
            asked = false
        }
    }

    Keys.onPressed: event => {
        const page = Math.max(1, Math.floor(height / Type.rowHeight) - 1)
        const control = event.modifiers & Qt.ControlModifier
        if (event.key === Qt.Key_C && event.modifiers === (Qt.AltModifier | Qt.ShiftModifier))
            copyPathAsked()
        else if (control && event.key === Qt.Key_C)
            copyAsked()
        else if (takesUndoKey && control && event.key === Qt.Key_Z && shown.log && shown.log.clearedCount > 0)
            undoAsked()
        else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)))
            currentItem ? menuAsked(currentItem, 16, currentItem.height) : menuAsked(list, 16, 16)
        else if (count === 0 || control)
            return
        else if (event.key === Qt.Key_Down)
            choose(currentIndex + 1)
        else if (event.key === Qt.Key_Up)
            choose(currentIndex - 1)
        else if (event.key === Qt.Key_PageDown)
            choose(currentIndex + page)
        else if (event.key === Qt.Key_PageUp)
            choose(currentIndex - page)
        else if (event.key === Qt.Key_Home)
            toNewest()
        else if (event.key === Qt.Key_End)
            choose(count - 1)
        else
            return
        event.accepted = true
    }

    delegate: LogRow {
        onMenuAsked: (over, x, y) => list.menuAsked(over, x, y)
    }

    footer: Item {
        readonly property bool capped: !!list.shown && !!list.shown.log && list.shown.log.dropped && list.shown.text.length === 0
                                       && list.shown.minimumSeverity === 0 && list.count > 0
        width: ListView.view ? ListView.view.width : 0
        height: capped ? Type.rowHeight + Type.tight : 0
        visible: capped
        Label {
            objectName: "logEnd"
            anchors { left: parent.left; leftMargin: Type.padding; right: parent.right; verticalCenter: parent.verticalCenter }
            font.pointSize: Type.caption
            color: Theme.textMuted
            elide: Text.ElideRight
            text: qsTr("The log keeps the last %L1 events. Older ones are gone.").arg(list.shown && list.shown.log ? list.shown.log.capacity : 0)
        }
    }

    // How many came while something else was being read.
    Basic.AbstractButton {
        id: newer
        objectName: "logNewer"
        visible: list.unseen > 0
        parent: list
        anchors { top: parent.top; topMargin: Type.tight; right: parent.right; rightMargin: Type.groupSpacing }
        height: Type.controlHeight
        leftPadding: Type.groupSpacing
        rightPadding: Type.groupSpacing
        focusPolicy: Qt.TabFocus
        text: list.unseen === 1 ? qsTr("1 new event") : qsTr("%L1 new events").arg(list.unseen)
        background: Rectangle {
            radius: height / 2
            color: newer.down ? Theme.buttonFillPressed : Theme.infoContainer
            border.width: newer.visualFocus ? 2 : 1
            border.color: newer.visualFocus ? Theme.focusRing : Theme.info
        }
        contentItem: Row {
            spacing: Type.spacing
            ToolIcon {
                visible: list.unseenSeverity > 0
                width: visible ? 14 : 0
                height: 14
                anchors.verticalCenter: parent.verticalCenter
                name: list.unseenSeverity >= 2 ? "error" : "warning"
                color: list.unseenSeverity >= 2 ? Theme.error : Theme.warning
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: newer.text
                font.pointSize: Type.caption
                color: Theme.infoLink
            }
            Chevron {
                anchors.verticalCenter: parent.verticalCenter
                width: 14
                height: 14
                rotation: -90
                color: Theme.infoLink
            }
        }
        onClicked: {
            list.toNewest()
            list.forceActiveFocus()
        }
        ToolTip.visible: hovered || visualFocus
        ToolTip.delay: 700
        ToolTip.text: qsTr("Show the newest (Home)")
        Accessible.name: qsTr("%1. Show the newest").arg(text)
    }
}
