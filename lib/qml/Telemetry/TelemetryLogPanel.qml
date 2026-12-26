// The log in a window: every event, the newest on top.
//
//   TelemetryLogPanel { log: dev.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
//
// - It says its name and folds to one line, the newest event; an error that nobody has looked at stays on
//   that line, whatever comes after it. `folded: true` begins so. Where a page, a tab or a dock says
//   the name already, `title: ""` takes the name and the fold away.
// - The filter finds the events that have every word typed, in any order, in their line, their source or their list; one
//   with a colon, "13:12", in the time too. Ctrl+F goes there from the whole window while this is its only log.
// - It follows the newest event until a person scrolls away or opens one further down. What is read then stays
//   where it is, a button says how many came, and Home follows again.
// - Copy and Save as… take the open event or what is shown, with their day. Clear can be undone.
//
// May still change. MIT.
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Telemetry.UX
import "LogPanels.js" as Panels

ThemedPane {
    id: panel
    objectName: "logPanel"
    // A TelemetrySession's `log`, or a TelemetryLog of the program's own.
    property TelemetryLog log: null
    property string title: qsTr("Log")
    property bool folded: false
    // What is looked for, and how bad an event is at least that is shown: Telemetry.Warning. The person
    // may change both.
    property alias filterText: found.text
    property alias minimumSeverity: found.minimumSeverity
    // Ctrl+Z in the list brings back what Clear took away. False where the window has an Undo of its own (an
    // UndoRouter): the key is that one's then, and the menu does not promise it.
    property bool takesUndoKey: true

    // Shows an event by its number (Device.log.problems.lineOf(key), or what added() told): opened, in the
    // middle, with the keys. A filter in the way is put aside, and the panel offers it back. False when it is
    // no longer in the log; the panel says so.
    function reveal(number) {
        if (own.shut) {
            // Its rows are laid out first.
            folded = false
            opening.wanted = number
            opening.restart()
            return own.lines !== null && own.lines.rowOf(number) >= 0
        }
        if (!own.lines)
            return false
        let row = found.rowOf(number)
        if (row < 0 && own.lines.rowOf(number) >= 0) {
            const text = found.text, least = found.minimumSeverity
            found.text = ""
            found.minimumSeverity = 0
            row = found.rowOf(number)
            notice.say(qsTr("The filter was put aside to show this event."), qsTr("Put it back"), () => own.filter(text, least))
        }
        if (row < 0) {
            notice.say(qsTr("This event is no longer in the log."))
            return false
        }
        list.openAt(row)
        return true
    }
    function focusList() { list.forceActiveFocus() }
    function focusFilter() {
        folded = false
        filter.forceActiveFocus()
        filter.selectAll()
    }
    // Asks where, and writes what is shown.
    function save() { own.save() }

    padding: 0
    background: Rectangle { color: Theme.surfaceWindow }
    implicitWidth: 28 * Type.bodyPixels
    implicitHeight: own.shut ? header.implicitHeight : header.implicitHeight + 6 * Type.rowHeight
    // Folded it is its line, whatever height it is given.
    Layout.minimumHeight: own.shut ? header.implicitHeight : header.implicitHeight + 2 * Type.rowHeight
    Layout.maximumHeight: own.shut ? header.implicitHeight : Number.POSITIVE_INFINITY
    SplitView.minimumHeight: Layout.minimumHeight
    SplitView.maximumHeight: Layout.maximumHeight
    Accessible.role: Accessible.Pane
    Accessible.name: own.titled ? title : qsTr("Log")

    Component.onCompleted: {
        Panels.enter(own)
        list.begin()
        if (!log)
            Listeners.warn(panel, "this panel has no log. Write log: Device.log")
    }
    Component.onDestruction: Panels.leave(own)

    LogFilterModel {
        id: found
        log: own.lines
        onFilterChanged: notice.pass()
    }

    QtObject {
        id: own
        readonly property LogModel lines: panel.log ? panel.log.lines : null
        readonly property int total: lines ? lines.count : 0
        readonly property int most: lines ? lines.capacity : 2000
        readonly property bool titled: panel.title.length > 0
        readonly property bool shut: titled && panel.folded
        readonly property bool filtered: found.text.length > 0 || found.minimumSeverity > 0
        readonly property bool narrow: panel.width < 360

        // ---- Ctrl+F ----
        readonly property bool seen: panel.visible
        readonly property var window: panel.Window.window
        property bool alone: false
        onSeenChanged: Panels.look()
        onWindowChanged: Panels.look()
        // Who has the keys: 1 this panel, 2 another that finds something in itself, the Device tree
        // or a file's text.
        readonly property int keys: {
            for (let at = panel.Window.activeFocusItem; at; at = at.parent) {
                if (at === panel)
                    return 1
                if (typeof at.find === "function" || typeof at.openFind === "function")
                    return 2
            }
            return 0
        }
        readonly property bool finds: panel.visible && (keys === 1 || (keys === 0 && alone))

        // ---- what a person asks for ----
        function filter(text, least) {
            found.text = text
            found.minimumSeverity = least
        }
        function openRow() { return found.mapToSource(found.index(list.currentIndex, 0)).row }
        function openText() { return list.currentIndex >= 0 ? lines.text([openRow()]) : "" }
        function openPath() { return list.currentItem ? list.currentItem.model.path : "" }
        function copyPath() {
            if (openPath().length > 0)
                Clipboard.setText(openPath())
        }
        function copyShown() {
            if (list.count > 0)
                Clipboard.setText(lines.text(found.sourceRows()))
        }
        // The event that is open, else all that are shown.
        function copy() {
            const one = list.currentIndex >= 0
            if (one)
                Clipboard.setText(openText())
            else
                copyShown()
            copied.count = one ? 1 : list.count
            copied.restart()
        }
        function chosenBy() {
            const words = found.text.length > 0 ? qsTr("with “%1”").arg(found.text) : ""
            const least = ["", qsTr("warnings and errors"), qsTr("errors only")][found.minimumSeverity]
            return [words, least].filter(part => part.length > 0).join(", ")
        }
        // What is shown at the press: more may come while the window is open.
        function save() {
            if (!lines || list.count === 0)
                return
            saveDialog.captured = filtered ? lines.fileText(found.sourceRows(), chosenBy()) : lines.fileText()
            saveDialog.events = list.count
            saveDialog.title = filtered ? qsTr("Save %L1 of %L2 events").arg(list.count).arg(total) : qsTr("Save the log")
            saveDialog.selectedFile = saveDialog.currentFolder + "/" + encodeURIComponent(lines.fileName(panel.title === qsTr("Log") ? "" : panel.title))
            saveDialog.open()
        }
        function saved(file) {
            const why = lines.saveText(file, saveDialog.captured)
            if (why.length > 0) {
                panel.log.error(why, qsTr("Log"))
                notice.say(why, "", null, { failed: true })
                return
            }
            const folder = String(file).replace(/\/[^\/]*$/, "")
            notice.say(saveDialog.events === 1 ? qsTr("1 event saved.") : qsTr("%L1 events saved.").arg(saveDialog.events),
                       qsTr("Show in folder"), () => Qt.openUrlExternally(folder))
        }
        function clear() {
            const gone = total
            lines.clear()
            list.follow = true
            notice.say(gone === 1 ? qsTr("1 event cleared.") : qsTr("%L1 events cleared.").arg(gone), qsTr("Undo"), undoClear, { lasting: true })
        }
        function undoClear() {
            notice.close()
            lines.undoClear()
        }
    }
    Timer { id: copied; property int count: 0; interval: 2000 }
    Timer { id: opening; property real wanted: 0; interval: 20; onTriggered: panel.reveal(wanted) }
    Shortcut { sequences: [StandardKey.Find]; enabled: own.finds; onActivated: panel.focusFilter() }

    TextMetrics { id: timeMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "00:00:00" }
    TextMetrics { id: sourceMetrics; font.pointSize: Type.caption; text: qsTr("Connection") }

    contentItem: ColumnLayout {
        spacing: 0

        PanelHeader {
            id: header
            objectName: "logHeader"
            Layout.fillWidth: true
            title: panel.title
            countText: !own.filtered || own.shut ? qsTr("%L1").arg(own.total)
                     : countAlone ? qsTr("%L1").arg(list.count) : qsTr("%L1 of %L2").arg(list.count).arg(own.total)
            countMost: qsTr("%L1 of %L2").arg(own.most).arg(own.most)
            countLeast: qsTr("%L1").arg(own.most)
            open: !panel.folded
            onFoldRequested: panel.folded = !panel.folded

            // It gives way by its own width, never by what is in it: the words of the levels get shorter, then the
            // count says only what is shown, then Copy and Clear go behind the dots. Save stays.
            readonly property real around: 3 * Type.padding + 3 * Type.tight + severity.leftPadding + severity.rightPadding
                                           + 3 * Type.controlHeight
            readonly property bool brief: width < lead + around + 4.5 * Type.bodyPixels + Math.ceil(wholeLevel.advanceWidth)
            readonly property real leastBeside: around + 3 * Type.bodyPixels + Math.ceil(briefLevel.advanceWidth)
            readonly property bool countAlone: width < lead + leastBeside
            readonly property bool dots: width < leadLeast + leastBeside
            TextMetrics { id: wholeLevel; font: severity.font; text: qsTr("Warnings and errors") }
            TextMetrics { id: briefLevel; font: severity.font; text: qsTr("Warnings") }

            LogLastLine {
                visible: own.shut
                Layout.fillWidth: true
                lines: own.lines
                looked: list.looked
                timeWidth: list.timeWidth
                brief: panel.width < 480
                onPressed: number => panel.reveal(number)
            }

            // Open: the count (beside the name where there is one), the filter, how bad, the tools.
            Label {
                objectName: "logCount"
                visible: !own.titled
                font.pointSize: Type.caption
                color: Theme.textMuted
                text: own.filtered || own.narrow ? header.countText : own.total === 1 ? qsTr("1 event") : qsTr("%L1 events").arg(own.total)
            }
            TextField {
                id: filter
                objectName: "logFilter"
                visible: !own.shut
                Accessible.name: qsTr("Filter the log")
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                // The keys are promised only where they work.
                placeholderText: own.finds && width > 7 * Type.bodyPixels ? qsTr("Filter (Ctrl+F)") : qsTr("Filter")
                text: found.text
                onTextEdited: own.filter(text, found.minimumSeverity)
                Keys.onDownPressed: list.enter()
                Keys.onReturnPressed: list.enter()
                Keys.onEnterPressed: list.enter()
                Keys.onEscapePressed: event => {
                    // Esc empties the filter; a second Esc goes back to the list.
                    if (text.length > 0)
                        own.filter("", found.minimumSeverity)
                    else
                        list.forceActiveFocus()
                    text = Qt.binding(() => found.text)
                    event.accepted = true
                }
            }
            ComboBox {
                id: severity
                objectName: "logSeverity"
                visible: !own.shut
                textRole: "label"
                valueRole: "minimum"
                model: [
                    { label: header.brief ? qsTr("All") : qsTr("All events"), minimum: 0 },
                    { label: header.brief ? qsTr("Warnings") : qsTr("Warnings and errors"), minimum: 1 },
                    { label: header.brief ? qsTr("Errors") : qsTr("Errors only"), minimum: 2 }
                ]
                currentIndex: found.minimumSeverity
                // The words of another width are another list, which begins at its first line.
                onModelChanged: currentIndex = Qt.binding(() => found.minimumSeverity)
                onActivated: {
                    own.filter(found.text, currentValue)
                    currentIndex = Qt.binding(() => found.minimumSeverity)
                }
                implicitContentWidthPolicy: ComboBox.WidestText
                Layout.preferredWidth: implicitWidth
                Layout.minimumWidth: implicitWidth
                Accessible.name: qsTr("Show")
            }
            Row {
                visible: !own.shut
                IconToolButton {
                    objectName: "logCopy"
                    visible: !header.dots
                    iconName: "copy"
                    text: copied.running ? (copied.count === 1 ? qsTr("1 event copied") : qsTr("%L1 events copied").arg(copied.count))
                        : list.currentIndex >= 0 ? qsTr("Copy the open event")
                        : own.filtered ? qsTr("Copy the %L1 events shown").arg(list.count) : qsTr("Copy all events")
                    shortcutText: copied.running ? "" : qsTr("Ctrl+C")
                    enabled: list.count > 0
                    onClicked: own.copy()
                }
                IconToolButton {
                    objectName: "logSave"
                    iconName: "save"
                    text: own.filtered ? qsTr("Save the %L1 events shown as…").arg(list.count) : qsTr("Save the log as…")
                    enabled: list.count > 0
                    onClicked: own.save()
                }
                IconToolButton {
                    objectName: "logClear"
                    visible: !header.dots
                    iconName: "clear"
                    text: qsTr("Clear the log")
                    note: qsTr("It can be undone.")
                    enabled: own.total > 0
                    onClicked: own.clear()
                }
                MoreButton {
                    objectName: "logMore"
                    visible: header.dots
                    text: qsTr("Copy and clear")
                    menu: menu
                }
            }
        }

        PanelNotice {
            id: notice
            objectName: "logNotice"
            visible: said.length > 0 && !own.shut
            Layout.fillWidth: true
        }

        LogList {
            id: list
            objectName: "logView"
            visible: !own.shut
            Layout.fillWidth: true
            Layout.fillHeight: true
            shown: found
            narrow: own.narrow
            takesUndoKey: panel.takesUndoKey
            watched: panel.visible && !own.shut
            timeWidth: Math.ceil(timeMetrics.advanceWidth) + 2
            sourceWidth: Math.ceil(sourceMetrics.advanceWidth) + 4
            Accessible.name: own.filtered ? qsTr("Log events, %L1 of %L2").arg(count).arg(own.total) : qsTr("Log events, %L1").arg(count)
            onMenuAsked: (over, x, y) => menu.popupOver(over, x, y)
            onCopyAsked: own.copy()
            onCopyPathAsked: own.copyPath()
            onUndoAsked: own.undoClear()

            // Nothing to show: none yet, none that match, none as bad as asked; and the way out.
            ColumnLayout {
                parent: list
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, implicitWidth)
                visible: list.count === 0
                spacing: 0
                Label {
                    objectName: "logEmpty"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: Theme.textMuted
                    text: !own.lines ? qsTr("This panel has no log. Write log: Device.log")
                        : own.total === 0 && own.lines.clearedCount > 0 ? qsTr("No events since %1.").arg(own.lines.clearedText)
                        : own.total === 0 ? qsTr("No events yet. Connecting, writes and calls are listed here.")
                        : found.text.length > 0 && found.minimumSeverity >= 2 ? qsTr("No errors match “%1”.").arg(found.text)
                        : found.text.length > 0 && found.minimumSeverity === 1 ? qsTr("No warnings or errors match “%1”.").arg(found.text)
                        : found.text.length > 0 ? qsTr("No events match “%1”.").arg(found.text)
                        : found.minimumSeverity >= 2 ? qsTr("No errors among %L1 events.").arg(own.total)
                        : qsTr("No warnings or errors among %L1 events.").arg(own.total)
                }
                LinkButton {
                    objectName: "logEmptyLink"
                    Layout.alignment: Qt.AlignHCenter
                    visible: own.total > 0
                    text: found.text.length > 0 ? qsTr("Clear the filter") : qsTr("Show all events")
                    onClicked: own.filter("", found.text.length > 0 ? found.minimumSeverity : 0)
                }
            }
        }
    }

    Menu {
        id: menu
        objectName: "logMenu"
        // The event it was opened on, also when that has left meanwhile.
        property string openText: ""
        property string openPath: ""
        // Of the list, not of the row: a row can go while its menu is open, and a menu whose item is no more
        // is out of sight and yet not closed, which takes every shortcut from the window.
        function popupOver(row, x, y) {
            const at = row.mapToItem(list, x, y)
            popup(list, at.x, at.y)
        }
        onAboutToShow: {
            openText = own.openText()
            openPath = own.openPath()
        }
        MenuItem {
            objectName: "logContextCopy"
            text: qsTr("&Copy\tCtrl+C")
            enabled: menu.openText.length > 0
            onTriggered: Clipboard.setText(menu.openText)
        }
        MenuItem {
            objectName: "logContextCopyPath"
            text: qsTr("Copy &path\tAlt+Shift+C")
            enabled: menu.openPath.length > 0
            onTriggered: Clipboard.setText(menu.openPath)
        }
        MenuItem {
            objectName: "logContextCopyShown"
            text: qsTr("Copy all &shown")
            enabled: list.count > 0
            onTriggered: own.copyShown()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "logContextSave"
            text: qsTr("&Save as…")
            enabled: list.count > 0
            onTriggered: own.save()
        }
        MenuItem {
            objectName: "logContextClear"
            text: qsTr("C&lear")
            enabled: own.total > 0
            onTriggered: own.clear()
        }
        MenuItem {
            objectName: "logContextUndoClear"
            visible: !!own.lines && own.lines.clearedCount > 0
            enabled: visible
            height: visible ? implicitHeight : 0
            text: panel.takesUndoKey ? qsTr("&Undo clear\tCtrl+Z") : qsTr("&Undo clear")
            onTriggered: own.undoClear()
        }
        onClosed: list.forceActiveFocus()
    }

    FileDialog {
        id: saveDialog
        objectName: "logSaveDialog"
        property string captured: ""
        property int events: 0
        // Where a person looks for it, not where the program was started; then where the last one went.
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Text (*.txt)")]
        defaultSuffix: "txt"
        onAccepted: own.saved(selectedFile)
    }
}
