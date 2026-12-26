// The device's defaults, one line under the table that takes them (DF-1): a
// button that puts them in the draft or the request, and beside it what the
// values become ("Kp 2.5, Ki 0.4 and 5 more"), or, while the button is grey,
// why. It sends nothing: Apply, Execute, Call or the Batch does. After a press
// the line offers Undo until the next change, since a Command and a Service
// have no Cancel. Whether it is there follows from the types alone, so neither
// a read nor an edit makes it come or go. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: bar
    objectName: "defaultsBar"
    // The EndpointPanel whose table it stands under.
    required property var panel
    // function(model, index, role): a row's role by its name.
    required property var roleAt
    // It waits at the pane's lower edge, over the rows.
    property bool waiting: false
    // A button had the focus and can hold it no more (ActionButton).
    signal focusFreed(bool shown)
    // The values are about to change: an editor open over one is left first.
    signal leaving()
    // The values at these paths have their defaults now, or have them no more;
    // null: some have.
    signal given(var paths)

    // What the backend says (EndpointDetails.defaultsUnder), and for which rows.
    property var tally: ({ declared: 0, differing: 0, known: false, away: [], replaced: 0 })
    property string counted: ""
    // The one value of an endpoint that is no struct and no array: its default in words.
    property string rootWords: ""
    // What the last press here replaced, by name and by path (null: some values).
    property var names: []
    property var paths: null

    readonly property bool batch: panel.actionsComponent !== null
    // A Field that cannot be read cannot be edited in Details either; in a Batch it can be written.
    readonly property bool takes: panel.commandSelected || panel.serviceSelected
        || panel.selectionInfo.writable === true && (batch || panel.selectionInfo.readable !== false)
    readonly property bool offered: panel.showSelection && panel.hasSelection && takes && tally.declared > 0
    readonly property bool single: rootWords.length > 0
    readonly property bool able: tally.known && tally.differing > 0 && !panel.changesOff && !panel.providerBusy
                                 && !panel.disconnected
    readonly property bool holdsFocus: button.visualFocus || undoLink.visualFocus

    // Its room under the table; waiting at the pane's edge it has some below too.
    readonly property real roomNeeded: Type.groupSpacing + Type.controlHeight
    implicitHeight: roomNeeded + Type.groupSpacing

    // ---- counting ----
    readonly property string scope: panel.memoryScope + "\n" + panel.selection
    // A read or a write of a moment changes nothing here but the button's colour.
    property bool longBusy: false
    // What to count again for. The backend tells of a change with every reading of a Watchlist too.
    readonly property string seen: [scope, panel.disconnected, panel.providerBusy, panel.changesOff,
                                    typeof panel.selectionInfo.compactForm].join("\n")
    readonly property int step: tally.replaced > 0 && panel.details && panel.details.history
                                ? panel.details.history.undoSerial : 0
    onSeenChanged: scope === counted ? later.restart() : count()
    onStepChanged: later.restart()
    Component.onCompleted: count()
    Connections {
        target: bar.panel.valuesModel
        ignoreUnknownSignals: true
        function onDataChanged() { later.restart() }
        function onModelReset() { later.restart() }
    }
    // Once for all the values a press or a read changes.
    Timer { id: later; interval: 0; onTriggered: bar.count() }
    readonly property bool busy: panel.providerBusy
    onBusyChanged: longBusy = false
    Timer { interval: 400; running: bar.busy; onTriggered: bar.longBusy = true }
    function count() {
        later.stop()
        if (panel.providerBusy && scope === counted)
            return
        counted = scope
        const said = panel.details && panel.hasSelection ? panel.details.defaultsUnder("") : null
        const values = panel.valuesModel
        const alone = !!said && said.declared === 1 && !!values && typeof values.hasChildren === "function"
                      && values.rowCount() === 1 && !values.hasChildren(values.index(0, 0))
        const words = alone ? roleAt(values, values.index(0, 0), "defaultWords") : ""
        rootWords = typeof words === "string" ? words : ""
        tally = {
            declared: said && said.declared ? said.declared : 0,
            differing: said && said.differing ? said.differing : 0,
            known: !!said && said.known !== false,
            away: said && said.away ? said.away : [],
            replaced: said && said.replaced ? said.replaced : 0
        }
    }

    // ---- acting ----
    // Gives the values at or under a row ("" for all of them) their defaults; how many.
    function reset(row) {
        leaving()
        const away = panel.details.defaultsUnder(row).away
        const set = panel.details.resetDefaultsUnder(row)
        if (set > 0) {
            names = away ? away.map(named) : []
            paths = away ? away.map(value => value.path) : null
            given(paths)
        }
        count()
        if (set > 0)
            words.Accessible.announce(doneWords)
        return set
    }
    // Enter presses as Space does; Ctrl+Enter stays Apply's, Execute's and Call's.
    function pressedBy(event, which) {
        event.accepted = (event.modifiers & ~Qt.KeypadModifier) === 0
        if (event.accepted && !event.isAutoRepeat)
            which.click()
    }
    function takeBack(shown) {
        leaving()
        if (panel.details.takeBackDefaults() > 0)
            given(paths)
        count()
        focusFreed(shown)
    }

    // ---- words ----
    function named(value) { return value.path.length > 0 ? value.path : panel.lastSegment(panel.selection, "") }
    // A state's name without its code, which the table and the tooltip have: "Auto" for "Auto (2)".
    function plain(words) { return words.replace(/^([^\s\d+-].*) \(-?\d+\)$/, "$1") }
    function becomes(value) { return qsTr("%1 %2", "a value's name, its default").arg(named(value)).arg(plain(value.defaultWords)) }
    // As many of the values as fit after lead, and how many more there are; no text when not one does.
    function listed(lead, room) {
        void noteMetrics.font
        const away = tally.away
        const fits = text => noteMetrics.advanceWidth(text) + 1 <= room
        let kept = { text: "", whole: false }
        let some = lead
        for (let i = 0; i < away.length; ++i) {
            some += (i > 0 ? ", " : "") + becomes(away[i])
            const left = tally.differing - i - 1
            const text = left > 0 ? qsTr("%1 and %L2 more").arg(some).arg(left) : some
            if (fits(text))
                kept = { text: text, whole: left === 0 }
            // The last one may fit where "and 1 more" did not.
            else if (left !== 1)
                break
        }
        return kept
    }
    // What the press would change, a value a line; the rest is in the table.
    readonly property int most: 20
    readonly property string changes: tally.away.slice(0, most).map(value =>
        qsTr("%1 %2, default %3").arg(named(value)).arg(value.unit ? value.value + " " + value.unit : value.value)
                                 .arg(value.defaultWords)).join("\n")
        + (tally.away.length > most ? "\n" + qsTr("and %L1 more").arg(tally.away.length - most) : "")
    readonly property string after: batch ? qsTr("Sent only when the Batch is executed.")
        : panel.commandSelected ? qsTr("Nothing is sent until Execute.")
        : panel.serviceSelected ? qsTr("Nothing is sent until Call.") : qsTr("Nothing is written until Apply.")
    // Why the button is grey.
    readonly property string busyWords: batch ? qsTr("The Batch is running")
        : panel.statusInfo.working === false ? qsTr("Another request is running") : panel.statusInfo.text
    readonly property string unknownWords: batch || panel.selectedCategory !== 1 ? qsTr("Takes no change now")
        : panel.valuesModel && panel.valuesModel.stale === true ? qsTr("Read it again first") : qsTr("Not read yet")
    readonly property string reason: panel.disconnected ? qsTr("No connection")
        : panel.providerBusy && (longBusy || !tally.known) ? busyWords
        : !tally.known ? unknownWords
        : tally.differing === 0 ? (single ? qsTr("At its default")
                                   : tally.declared === 1 ? qsTr("The one default is in place")
                                   : qsTr("All %L1 defaults are in place").arg(tally.declared))
        : panel.changesOff ? qsTr("Changes are off") : ""
    // Locked, what differs is still worth reading; while something runs it is not.
    readonly property bool listing: reason.length === 0 || tally.known && tally.differing > 0 && !longBusy && !panel.disconnected
    // What the last press did, while it can be taken back.
    readonly property bool done: tally.replaced > 0 && !panel.changesOff && !panel.disconnected && !longBusy
    readonly property string doneWords: tally.replaced === 1
        ? (names.length === 1 ? qsTr("%1 reset", "a value was given its default").arg(names[0]) : qsTr("1 value reset"))
        : qsTr("%Ln values reset", "", tally.replaced)
    readonly property string doneName: tally.replaced === 1 ? qsTr("Undo: reset 1 value to its default")
                                                            : qsTr("Undo: reset %Ln values to their defaults", "", tally.replaced)

    // ---- the button's words, whole or short ----
    readonly property string whole: single ? qsTr("Reset to default (%1)").arg(plain(rootWords))
        : tally.differing > 1 ? qsTr("Reset %Ln values to their defaults", "", tally.differing)
        : tally.differing === 1 && tally.away.length === 1
          ? qsTr("Reset %1 to default (%2)").arg(named(tally.away[0])).arg(plain(tally.away[0].defaultWords))
        : tally.differing === 1 || tally.declared === 1 ? qsTr("Reset 1 value to its default")
        : qsTr("Reset values to their defaults")
    readonly property real room: width - 2 * Type.padding
    function buttonWidth(text) {
        void buttonMetrics.font
        return Math.ceil(buttonMetrics.advanceWidth(text)) + button.leftPadding + button.rightPadding + 2
    }
    // What stands beside a grey button and may not be left out.
    readonly property real beside: done ? noteMetrics.advanceWidth(doneWords) + dot.width + undoLink.implicitWidth + 2 * note.spacing
                                        : able ? 0 : noteMetrics.advanceWidth(reason)
    readonly property bool wholeFits: buttonWidth(whole) + (beside > 0 ? Type.groupSpacing + Math.ceil(beside) + 1 : 0) <= room
    readonly property string shown: {
        if (wholeFits)
            return whole
        const one = able && tally.differing === 1 && !single ? qsTr("Reset 1 value to its default") : ""
        return one.length > 0 && buttonWidth(one) <= room ? one
             : single ? qsTr("Reset to default") : qsTr("Reset to defaults")
    }
    FontMetrics { id: buttonMetrics; font: button.font }
    FontMetrics { id: noteMetrics; font: words.font }

    // Waiting at the pane's lower edge it lies over the rows, which neither
    // show through it nor answer the pointer under it.
    Rectangle {
        visible: bar.waiting
        anchors.fill: parent
        color: Theme.surfaceWindow
        Rectangle { width: parent.width; height: 1; color: Theme.outlineVariant }
        MouseArea { anchors.fill: parent }
        HoverHandler { blocking: true }
    }
    ActionButton {
        id: button
        objectName: "detailsDefaultsButton"
        x: Type.padding
        y: Type.groupSpacing
        width: Math.min(implicitWidth, bar.room)
        height: Type.controlHeight
        // A click takes no focus: an editor above it closes with the click and
        // not with the press, or its line goes, the button moves up from under
        // the pointer and the click is lost.
        focusPolicy: Qt.TabFocus
        words: bar.shown
        enabled: bar.able
        // Spoken too, so nothing is in the hover alone.
        tip: bar.able ? bar.changes + "\n" + bar.after
            : [bar.done ? bar.doneWords : bar.reason, bar.changes].filter(part => part.length > 0).join("\n")
        onClicked: bar.reset("")
        Keys.onReturnPressed: event => bar.pressedBy(event, button)
        Keys.onEnterPressed: event => bar.pressedBy(event, button)
        onFocusFreed: shown => bar.focusFreed(shown)
    }
    Row {
        id: note
        x: button.x + button.width + Type.groupSpacing
        y: button.y
        height: Type.controlHeight
        spacing: Type.spacing
        readonly property real room: Math.max(0, bar.width - x - Type.padding)
        readonly property var list: {
            const lead = bar.reason.length > 0 ? bar.reason + " \u00b7 " : ""
            const wanted = bar.tally.differing > 1 || bar.tally.differing === 1 && !bar.single && !bar.wholeFits
            return wanted && bar.listing ? bar.listed(lead, room) : ({ text: "", whole: false })
        }
        visible: words.text.length > 0
        Label {
            id: words
            objectName: "defaultsNote"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, Math.max(0, note.room - (undoLink.visible ? undoLink.width + dot.width + 2 * note.spacing : 0)))
            elide: Text.ElideRight
            textFormat: Text.PlainText
            font.pointSize: Type.caption
            color: Theme.textMuted
            text: bar.done ? bar.doneWords : note.list.text.length > 0 ? note.list.text : bar.reason
            Accessible.description: text === button.tip ? "" : button.tip
            HoverHandler { id: noteHover }
            // What is cut here, and what a grey button does not show itself.
            PlainToolTip {
                objectName: "defaultsNoteToolTip"
                delay: 700
                visible: noteHover.hovered && text.length > 0 && text !== words.text && !(bar.able && note.list.whole)
                text: button.tip
            }
        }
        Label {
            id: dot
            anchors.verticalCenter: parent.verticalCenter
            visible: undoLink.visible
            text: "\u00b7"
            font.pointSize: Type.caption
            color: Theme.textMuted
            Accessible.ignored: true
        }
        LinkButton {
            id: undoLink
            objectName: "defaultsUndo"
            anchors.verticalCenter: parent.verticalCenter
            focusPolicy: Qt.TabFocus
            visible: bar.done && !bar.panel.providerBusy
            text: qsTr("Undo")
            font.pointSize: Type.caption
            Accessible.name: bar.doneName
            onClicked: bar.takeBack(visualFocus)
            Keys.onReturnPressed: event => bar.pressedBy(event, undoLink)
            Keys.onEnterPressed: event => bar.pressedBy(event, undoLink)
        }
    }
}
