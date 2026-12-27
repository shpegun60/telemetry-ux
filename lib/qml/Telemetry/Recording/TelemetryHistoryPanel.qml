// What was recorded, in a window: its runs, its values as lines over time, and every
// reading of them as a CSV file.
//
//   TelemetryHistoryPanel { history: past; paths: ["room/Temperature"] }
//
// - The newest run is shown, the one being written followed. The list of runs chooses
//   another, or all of them one after another; + Value draws any value the run has, and
//   one of an earlier run over this one.
// - Its picture of a disk saves every reading: of what is in view, of the whole run, of
//   all its values.
// - It says whether the program records now, what stopped it and what to do, and what
//   the device has not.
// - A day under the graph shows the whole of it (D, Page Up, Page Down); F6 goes between
//   the first line and the graph.
// - In a wide place everything is on one line, in a narrow one on two. Its name folds it
//   to that line where something else in the column takes the room; `title: ""` takes
//   name and fold away, where a tab or a dock says the name.
//
// May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "HistoryWords.js" as Words

ThemedPane {
    id: panel
    // What is shown: a TelemetryHistory.
    property alias history: look.history
    // What is drawn at first, where the run has it. The person may take it off.
    property alias paths: look.paths
    property string title: qsTr("History")
    property bool folded: false
    // Controls of the program's own, at the end of the line.
    default property alias content: extras.data
    // A RecordedTraces of the program's own in the place of the panel's: its file, its runs and
    // its words. The panel says nothing of a recorder then.
    property var traces: look
    readonly property alias plot: plot
    // The counts of a recording that is written, for the tip of the run.
    property string recordingDetail: ""
    // The recording's file is to be shown in the system's file manager. The panel opens its folder
    // itself; with traces of the program's own that is the program's to do.
    signal showInFolderRequested(string localPath)

    padding: 0
    background: Rectangle { color: Theme.surfaceWindow }
    implicitWidth: 36 * Type.bodyPixels
    implicitHeight: own.shut ? own.lineHeight : 20 * Type.bodyPixels
    Layout.fillWidth: true
    Layout.fillHeight: !own.shut
    Layout.minimumWidth: 21 * Type.bodyPixels
    Layout.minimumHeight: own.shut ? own.lineHeight : 13 * Type.bodyPixels
    Layout.maximumHeight: own.shut ? own.lineHeight : Number.POSITIVE_INFINITY
    Accessible.role: Accessible.Pane
    Accessible.name: own.titled ? title : qsTr("History")

    TelemetryHistoryTraces {
        id: look
        // Hours and weeks are looked for by the clock.
        fromStart: false
    }
    HistoryNow {
        id: now
        history: look.history
        traces: panel.traces
        onFailedChanged: {
            if (failed)
                panel.Accessible.announce(stopShort)
            else if (kind === "on" || kind === "part")
                panel.Accessible.announce(qsTr("Recording goes on."))
        }
    }
    HistorySaving {
        id: saving
        traces: panel.traces
        plot: plot
        log: now.recorder && now.recorder.session ? now.recorder.session.log : null
        source: own.titled ? panel.title : qsTr("History")
        sessions: !own.whole
        onSaid: (words, link, leads, failed) => note.say(words, link, leads, failed)
    }
    // What the panel's own last action did, until its × or the next.
    QtObject {
        id: note
        property string said: ""
        property string link: ""
        property string leads: ""
        property bool failed: false
        function say(words, link, leads, failed) {
            note.said = words
            note.link = link
            note.leads = leads
            note.failed = failed
            panel.Accessible.announce(words)
        }
        function follow() {
            if (leads === "folder")
                saving.showInFolder()
            else if (leads === "again" && saving.again())
                said = ""
            else if (leads === "elsewhere")
                saving.ask(saving.asked, false)
            else if (leads === "clock")
                panel.traces.fromStart = false
        }
    }
    QtObject {
        id: own
        readonly property real lineHeight: Type.controlHeight + 2 * Type.tight + 1
        readonly property bool titled: panel.title.length > 0
        // The panel's own traces: a program's window, whose runs are whole.
        readonly property bool whole: panel.traces === look
        readonly property bool told: !whole || panel.history !== null
        readonly property bool shut: titled && panel.folded
        readonly property bool shown: now.hasRun && !shut
        // A list hangs on its button: with the last run gone it would stand there alone. (One that
        // changes its line is out of sight too, for a moment, and keeps its list.)
        onShownChanged: {
            if (shown)
                return
            for (const each of [runs, add, save])
                each.closeList()
        }
        // The name folds the panel only where that gives somebody room: something else in the
        // same column that fills it.
        readonly property bool folds: {
            const column = panel.parent
            if (!titled)
                return false
            if (panel.folded)
                return true
            for (let i = 0; column && i < column.children.length; ++i) {
                const other = column.children[i]
                if (other !== panel && other.visible && other.Layout && other.Layout.fillHeight && other.y !== panel.y
                        && !(other instanceof ColumnLayout) && !(other instanceof RowLayout) && !(other instanceof GridLayout))
                    return true
            }
            return false
        }

        // Where the controls stand: 2 all on one line, 1 on two, 0 on two and the state at the end of
        // the second. By the panel's width alone, never by the length of a word; the traces of the
        // program's own have the plot's one line, as it gives way.
        readonly property int fits: !whole ? 2 : panel.width >= 54 * Type.bodyPixels ? 2 : panel.width >= 30 * Type.bodyPixels ? 1 : 0
        property int place: 2
        // Each control is there once, and one that changes its line is out of sight for a moment: the
        // keys stay on it.
        onFitsChanged: {
            const held = [fold, runs, add, tells, save].find(each => each.activeFocus)
            place = fits
            if (held)
                Qt.callLater(() => held.forceActiveFocus(Qt.OtherFocusReason))
        }
        readonly property bool oneLine: shown && place === 2
        readonly property bool narrow: whole && place === 0
        // What stands behind the state at the end of the plot's line, and is not to be pushed out.
        readonly property real behind: place !== 2 ? 0 : save.implicitWidth + Type.spacing
                                                         + (extras.children.length > 0 ? extras.implicitWidth + Type.spacing : 0)
        readonly property real stateRoom: plot.headerRoom - plot.headerMinimum - Type.groupSpacing - behind

        // The seconds of what is shown.
        readonly property real length: {
            if (!whole || !now.hasRun)
                return 0
            const runs = panel.traces.runs, all = panel.traces.allRuns
            const from = all ? runs[runs.length - 1].startUtcMs : panel.traces.run.startUtcMs
            const to = all ? runs[0].endUtcMs : panel.traces.run.endUtcMs
            return Math.max(1, (to - from) / 1000)
        }

        // ---- nothing to draw ----
        readonly property string lacking: {
            const values = panel.traces.values, asked = panel.paths
            if (!whole || panel.traces.allRuns || asked.length === 0 || values.length === 0 || asked.some(path => values.some(value => value.path === path)))
                return ""
            const has = values.length === 1 ? qsTr("+ Value has the one that was.") : qsTr("+ Value has the %1 that were.").arg(values.length)
            return (asked.length === 1 ? qsTr("%1 was not recorded in this run.").arg(asked[0])
                                       : qsTr("None of the %1 values of this window was recorded in this run.").arg(asked.length)) + " " + has
        }
        readonly property string emptyWords: !told ? qsTr("This panel was not told what to show. The lines in the program:")
            : panel.traces.problem.length > 0 ? panel.traces.problem
            : look.missing ? qsTr("There is no file %1.").arg(Words.desktopPath(look.history.filePath))
            : panel.traces.hasDatabase && panel.traces.busy ? qsTr("Reading the recording…")
            : now.kind === "none" ? qsTr("Nothing is recorded: the device is connected, and it has none of the values this program records.")
            : qsTr("Nothing is recorded yet.")
        readonly property string emptyMore: !told ? ""
            // Which file it was: the words before it do not name it.
            : panel.traces.problem.length > 0 ? Words.desktopPath(panel.traces.databasePath)
            : look.missing ? qsTr("It is shown as soon as it is there.")
            : now.kind === "away" ? qsTr("Recording begins when the device is connected.")
            : now.kind === "none" ? qsTr("Recording begins when the device has one of them. Their names are in the program, in paths of its TelemetryRecorder.")
            : now.kind === "waits" ? qsTr("The device is connected. Recording begins in a moment.")
            : now.kind === "off" ? qsTr("This program is not recording now.")
            : now.kind === "on" || now.kind === "part" ? qsTr("The first readings are on their way.") : ""

        // A value of another run is laid over this one: both from their start, or it stands days
        // beside it. With the last of them the axis goes back.
        readonly property bool laid: whole && plot.plotted.some(path => panel.traces.isOverlay(path))
        property bool turned: false
        onLaidChanged: {
            if (laid && !panel.traces.fromStart && !panel.traces.allRuns) {
                turned = true
                panel.traces.fromStart = true
                note.say(qsTr("Both runs are drawn from their start."), qsTr("Time of day"), "clock", false)
            } else if (!laid && turned) {
                panel.traces.fromStart = false
            }
        }
        readonly property bool fromStart: panel.traces.fromStart
        onFromStartChanged: {
            if (fromStart)
                return
            turned = false
            if (note.leads === "clock")
                note.said = ""
        }

        // The day in view, where the graph shows another than the run began.
        readonly property string dayInView: {
            const view = plot.view
            if (!whole || !now.hasRun || view.showAll || view.spanSeconds > 129600)
                return ""
            const middle = view.rightUtcMs - view.spanSeconds * 500
            return !panel.traces.allRuns && Words.sameDay(middle, panel.traces.run.startUtcMs) ? "" : qsTr("at %1").arg(Words.dayName(middle))
        }
        // Of the run that was just chosen, what is to be seen of it; null: the whole.
        property var part: null
    }

    // F6: from the first line into the graph, and back.
    Keys.onPressed: event => {
        if (event.key !== Qt.Key_F6 || event.modifiers !== Qt.NoModifier || !own.shown)
            return
        const next = plot.view.activeFocus ? runs : plot.view
        next.forceActiveFocus(Qt.TabFocusReason)
        event.accepted = true
    }

    // ---- each control once; the lines below say where it stands ----
    FoldTitle {
        id: fold
        objectName: "panelFold"
        visible: false
        text: panel.title
        checked: !panel.folded
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        onClicked: {
            panel.folded = !panel.folded
            checked = Qt.binding(() => !panel.folded)
        }
        ToolTip.visible: hovered || visualFocus
        ToolTip.delay: 700
        ToolTip.text: panel.folded ? qsTr("Open %1").arg(panel.title) : qsTr("Fold %1 to one line").arg(panel.title)
    }
    Label {
        id: called
        objectName: "historyName"
        visible: false
        leftPadding: Type.spacing
        rightPadding: Type.tight
        text: panel.title
        textFormat: Text.PlainText
        font.weight: Type.headingWeight
        color: Theme.textPrimary
        Accessible.role: Accessible.Heading
    }
    HistoryState {
        id: tells
        visible: false
        kind: now.kind
        tip: now.tip
        // Folded, the line beside it says all of it; narrow, the word where it has room, its sign always.
        brief: own.shut ? now.failed || now.kind === "none" || now.stop !== null
                        : own.shown && own.place !== 1 && own.stateRoom < whole
    }
    HistoryRunPicker {
        id: runs
        visible: false
        history: panel.traces
        recordingDetail: panel.recordingDetail
        sessions: !own.whole
        brief: own.narrow
        dayInView: own.dayInView
        onShowInFolderRequested: localPath => {
            panel.showInFolderRequested(localPath)
            if (own.whole)
                Qt.openUrlExternally(Words.folderUrl(localPath))
        }
    }
    HistoryAddValue {
        id: add
        visible: false
        history: panel.traces
    }
    HistorySave {
        id: save
        visible: false
        offered: saving.kinds.length > 0
        savings: saving.savings
        busyWith: saving.running ? saving.file : ""
        onAboutToShow: panel.traces.countSavings()
        onChosen: what => saving.ask(what, false)
    }
    RowLayout { id: extras; visible: false; spacing: Type.spacing }

    HistoryLine {
        id: stopLine
        objectName: "historyStopped"
        visible: false
        Layout.fillWidth: true
        failed: true
        closable: false
        said: now.failed ? now.stopShort + "." : now.noneWords
        more: now.failed ? now.stopMore : now.hasRun ? qsTr("What is shown was recorded before.") : ""
    }
    // After a stop: it is over, and what is missing stays said until somebody puts it away.
    HistoryLine {
        id: afterLine
        objectName: "historyAfterStop"
        visible: false
        Layout.fillWidth: true
        warns: true
        said: !now.stop ? "" : qsTr("%1: %2.").arg(now.stopWords).arg(now.stop.why) + (now.recorder.recording ? " " + qsTr("Recording goes on.") : "")
        link: qsTr("Show it")
        onLinkClicked: {
            const wide = Math.max(10000, (now.stop.toUtcMs - now.stop.fromUtcMs) * 1.5)
            const part = { from: now.stop.fromUtcMs - wide, to: now.stop.toUtcMs + wide }
            // The run it is in, where another is shown: it is there a turn later.
            const at = panel.traces.runs.findIndex(run => run.runId === now.recorder.runId)
            if (!panel.traces.allRuns && panel.traces.runIndex !== at) {
                own.part = part
                panel.traces.selectRun(at)
            } else {
                plot.view.showBetween(part.from, part.to)
            }
        }
        onClosed: now.put = now.stop.toUtcMs
    }
    HistoryLine {
        id: missedLine
        objectName: "historyMissedLine"
        visible: false
        Layout.fillWidth: true
        warns: true
        said: now.missedSaid ? now.missedWords : ""
        onClosed: now.missedPut = now.missedNames
    }
    HistoryLine {
        id: savingLine
        objectName: "historySaving"
        visible: false
        Layout.fillWidth: true
        running: saving.running
        progress: saving.running ? saving.saver.saving : -1
        closable: false
        said: saving.words
        link: qsTr("Cancel")
        onLinkClicked: saving.cancel()
    }
    HistoryLine {
        id: noteLine
        objectName: "historyNote"
        visible: false
        Layout.fillWidth: true
        said: note.said
        link: note.link
        failed: note.failed
        onLinkClicked: note.follow()
        onClosed: note.said = ""
    }

    contentItem: Item {
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            Rectangle {
                id: bar
                objectName: "historyBar"
                visible: own.whole && !own.oneLine || own.shut
                Layout.fillWidth: true
                Layout.preferredHeight: own.lineHeight
                color: own.titled ? Theme.surfaceBar : "transparent"
                RowLayout {
                    anchors { fill: parent; leftMargin: Type.tight; rightMargin: Type.tight; topMargin: Type.tight; bottomMargin: Type.tight + 1 }
                    spacing: own.narrow ? Type.tight : Type.padding
                    LayoutItemProxy { target: fold; visible: bar.visible && own.titled && own.folds }
                    LayoutItemProxy { target: called; visible: bar.visible && own.titled && !own.folds }
                    LayoutItemProxy { target: runs; visible: bar.visible && own.shown }
                    LayoutItemProxy { target: add; visible: bar.visible && own.shown }
                    LayoutItemProxy { target: tells; visible: bar.visible && own.shut && now.kind.length > 0 }
                    // Folded: which recording, what is the matter, what is being saved.
                    Label {
                        id: folded
                        objectName: "historyLastLine"
                        visible: own.shut
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        font.pointSize: Type.caption
                        color: now.failed || now.kind === "none" ? Theme.textPrimary : Theme.textSecondary
                        text: now.failed || now.kind === "none" ? now.line : saving.running ? qsTr("Saving %1, %2 %").arg(saving.file).arg(saving.percent) : now.line
                        HoverHandler { id: overFolded }
                        ToolTip.visible: overFolded.hovered && truncated
                        ToolTip.delay: 500
                        ToolTip.text: text
                    }
                    Item { Layout.fillWidth: true; visible: !folded.visible }
                    LayoutItemProxy { target: extras; visible: bar.visible && !own.shut && extras.children.length > 0 }
                    LayoutItemProxy { target: tells; visible: bar.visible && !own.shut && now.kind.length > 0 && !(own.shown && own.narrow) }
                    LayoutItemProxy { target: save; visible: bar.visible && own.shown }
                }
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: 1
                    color: Theme.outlineVariant
                }
            }
            LayoutItemProxy { target: stopLine; visible: now.failed && !own.shut && !own.shown; Layout.fillWidth: true }
            TracePlot {
                id: plot
                objectName: "historyPlot"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: own.shown
                focus: true
                traces: panel.traces.traces
                recording: true
                writing: panel.traces.writing
                length: own.length
                runName: panel.traces.run.name !== undefined ? panel.traces.run.name : ""
                headerColor: own.oneLine && own.titled ? Theme.surfaceBar : "transparent"
                leadingShown: own.oneLine
                trailingWidth: !own.whole ? -1 : (own.place === 1 || now.kind.length === 0 ? 0 : tells.implicitWidth) + (own.place === 2 ? own.behind : 0)
                briefChips: own.narrow
                leading: [
                    LayoutItemProxy { target: fold; visible: own.oneLine && own.titled && own.folds },
                    LayoutItemProxy { target: called; visible: own.oneLine && own.titled && !own.folds },
                    LayoutItemProxy { target: runs; visible: own.oneLine },
                    LayoutItemProxy { target: add; visible: own.oneLine },
                    ToolSeparator { visible: own.oneLine }
                ]
                trailing: [
                    LayoutItemProxy { target: extras; visible: own.oneLine && extras.children.length > 0 },
                    LayoutItemProxy { target: tells; visible: own.shown && (own.oneLine || own.narrow) && now.kind.length > 0 },
                    LayoutItemProxy { target: save; visible: own.oneLine }
                ]
                belowShown: stopShown || afterShown || missedShown || saving.running || noteShown
                readonly property bool stopShown: now.failed || now.kind === "none"
                readonly property bool afterShown: now.stop !== null
                readonly property bool missedShown: now.missedSaid
                readonly property bool noteShown: note.said.length > 0 && !saving.running
                below: [
                    LayoutItemProxy { target: stopLine; visible: own.shown && plot.stopShown; Layout.fillWidth: true },
                    LayoutItemProxy { target: afterLine; visible: own.shown && plot.afterShown; Layout.fillWidth: true },
                    LayoutItemProxy { target: missedLine; visible: own.shown && plot.missedShown; Layout.fillWidth: true },
                    LayoutItemProxy { target: savingLine; visible: own.shown && saving.running; Layout.fillWidth: true },
                    LayoutItemProxy { target: noteLine; visible: own.shown && plot.noteShown; Layout.fillWidth: true }
                ]
                savings: saving.named
                onSavingRequested: what => saving.ask(what, true)
                emptyText: panel.traces.problem.length > 0 ? panel.traces.problem
                         : own.whole && panel.traces.values.length === 0 ? qsTr("Reading the recording…")
                         : own.lacking.length > 0 ? own.lacking
                         : own.whole ? qsTr("Nothing is drawn. + Value lists what this run recorded.")
                         : panel.traces.allRuns ? qsTr("Choose + Value to plot a value across every run.")
                                                : qsTr("Choose + Value to plot a value recorded in this run.")
                emptyHint: ""
                waitingText: panel.traces.problem.length > 0 ? panel.traces.problem
                           : panel.traces.loading ? qsTr("Reading the recording…")
                           : panel.traces.allRuns ? qsTr("No readings of these values in any run.")
                                                  : qsTr("No readings of these values in this run.")
                // Why the recording can't be read stands over the graph.
                message: panel.traces.problem.length > 0 ? panel.traces.problem
                       : !panel.traces.emptyView ? ""
                       : own.whole ? qsTr("No readings here.")
                       : panel.traces.allRuns ? qsTr("No readings here. Press All to see every run.") : qsTr("No readings here. Press All to see the whole run.")
                messageLink: !own.whole || panel.traces.problem.length > 0 ? "" : panel.traces.allRuns ? qsTr("Show every run") : qsTr("Show the whole run")
                onMessageLinkClicked: view.choosePreset(0)
            }
            HistoryEmpty {
                visible: own.whole && !own.shut && !now.hasRun
                Layout.fillWidth: true
                Layout.fillHeight: true
                words: own.emptyWords
                more: own.emptyMore
                names: own.told && now.kind === "none" ? now.recorder.paths : []
                code: own.told ? "" : "TelemetryHistory { id: past; recorder: recorder }\nTelemetryHistoryPanel { history: past }"
            }
        }
        // A run is being read: under the first line, and it moves nothing.
        ProgressLine {
            objectName: "historyReading"
            anchors { left: parent.left; right: parent.right }
            y: own.lineHeight - 1
            thickness: 2
            visible: own.whole && !own.shut
            running: panel.traces.hasDatabase && panel.traces.loading && panel.traces.problem.length === 0
            description: qsTr("Reading the recording…")
        }
    }

    // The axis is the traces' to keep; every run is on the time of day.
    Binding { target: plot.view; property: "fromStart"; value: panel.traces.fromStart }
    Connections {
        target: plot.view
        function onViewChanged() {
            if (panel.traces.allRuns) {
                if (plot.view.fromStart)
                    plot.view.fromStart = false
            } else if (panel.traces.fromStart !== plot.view.fromStart) {
                panel.traces.fromStart = plot.view.fromStart
            }
        }
    }
    // Another run: the whole of it, and nothing pinned on the one before.
    Connections {
        target: panel.traces
        function onRunChanged() {
            // The axis first: into or out of every run, the binding hears of it a turn later,
            // and the view's change below would write the old axis back.
            plot.view.fromStart = panel.traces.fromStart
            plot.view.clearEnd()
            plot.view.clearReference()
            plot.view.hideCursor()
            plot.view.choosePreset(0)
            if (own.part)
                plot.view.showBetween(own.part.from, own.part.to)
            own.part = null
        }
    }
    Component.onCompleted: {
        own.place = own.fits
        panel.traces.view = plot.view
        plot.view.choosePreset(0)
        if (!own.told)
            Listeners.warn(panel, "this panel was not told what to show. Write history: with the id of a TelemetryHistory")
    }
    Component.onDestruction: {
        if (panel.traces && panel.traces.view === plot.view)
            panel.traces.view = null
    }
}
