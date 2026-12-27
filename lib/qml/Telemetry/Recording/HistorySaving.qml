// What the panel of a recording saves, and what it says of it: which readings there are to save, the desktop's window for
// where, and the end of it. The traces do it (RecordedTraces.saveReadings), in the background. MIT.
import QtCore
import QtQuick
import QtQuick.Dialogs
import Telemetry
import Telemetry.UX
import "HistoryWords.js" as Words

Item {
    id: saving
    objectName: "historySaves"
    visible: false
    required property var traces
    required property TracePlot plot
    // The log of the program that has a saved file as a line; null for none.
    property TelemetryLog log: null
    property string source: ""
    // The runs are listed by their sessions, and one of several is shown.
    readonly property bool sessions: traces.wholeRuns !== true
    readonly property bool part: sessions && !traces.allRuns && traces.run.sessions > 1

    readonly property ValuesSaver saver: traces.traces.saver
    readonly property bool running: saver !== null && saver.saving >= 0
    readonly property string file: saver ? Words.fileName(saver.file) : ""
    readonly property int percent: running ? Math.floor(100 * saver.saving) : 0
    readonly property string words: !running ? "" : qsTr("Saving %1… %2 %").arg(file).arg(percent)
                                                    + (saver.secondsLeft >= 0 ? ", " + leftWords(saver.secondsLeft) : "")
    // What is said when it is over: the words, its link and what that does ("folder", "again", "").
    signal said(string words, string link, string leads, bool failed)

    // What can be saved now, by name: the graph's menu has them. By a word, so that it is another
    // array only when it is another choice.
    readonly property bool pinned: plot.view.referenceShown && plot.view.endShown
    readonly property string kinds: {
        const drawn = plot.plotted, own = drawn.filter(path => !traces.isOverlay(path)).length
        const read = traces.values.filter(value => value.hasSamples !== false).length
        const seen = drawn.length > 0 && !traces.emptyView && (pinned || !plot.view.showAll || own < drawn.length)
        return [seen ? (pinned ? "between" : "view") : "", own > 0 ? "run" : "", read > own ? "all" : ""].filter(kind => kind.length > 0).join(" ")
    }
    readonly property var named: {
        const every = traces.allRuns
        const text = { between: qsTr("Save from the reference to the end as CSV…"), view: qsTr("Save what is in view as CSV…"),
                       run: every ? qsTr("Save every run as CSV…") : part ? qsTr("Save this session as CSV…") : qsTr("Save the whole run as CSV…"),
                       all: every ? qsTr("Save every run with all its values…") : part ? qsTr("Save this session with all its values…")
                                                                                       : qsTr("Save the whole run with all its values…") }
        return kinds.length === 0 ? [] : kinds.split(" ").map(kind => ({ what: kind === "between" ? "view" : kind, text: text[kind] }))
    }
    // The same for the list, with their times and rows, once count() has asked for them.
    readonly property var savings: traces.savings.map(entry => {
        const every = traces.allRuns ? qsTr("Every run") : part ? qsTr("This session") : qsTr("The whole run")
        const on = entry.what !== "view" && traces.run.recording === true
        const times = Words.raised(Words.span(entry.fromUtcMs, entry.toUtcMs, on))
        const rows = entry.rows === 1 ? qsTr("1 row") : entry.about ? qsTr("about %1 rows").arg(Words.count(entry.rows))
                                                                    : qsTr("%1 rows").arg(Words.count(entry.rows))
        return { what: entry.what, none: entry.rows === 0, pending: entry.rows < 0,
                 text: entry.what === "all" ? qsTr("%1 with all its %2 values…").arg(every).arg(entry.values)
                     : entry.what === "run" ? every + "…"
                     : entry.pinned ? qsTr("From the reference to the end…") : qsTr("What is in view…"),
                 detail: entry.rows < 0 ? times : entry.rows === 0 ? qsTr("%1, no readings").arg(times) : qsTr("%1, %2").arg(times).arg(rows),
                 note: entry.rows < 1048576 ? ""
                     : qsTr("More than a spreadsheet opens (%1). Save it a day at a time: press a day under the graph first.").arg(Words.count(1048576)) }
    })

    function leftWords(seconds) {
        return seconds < 60 ? qsTr("about %1 s left").arg(Math.max(1, Math.round(seconds))) : qsTr("about %1 min left").arg(Math.round(seconds / 60))
    }
    // "room 2026-12-26 0705.csv": the file and the day it begins with.
    function nameOf(what) {
        const entry = traces.savings.find(each => each.what === what)
        return Words.fileName(traces.databasePath).replace(/\.sqlite$/i, "") + " "
               + Qt.formatDateTime(new Date(entry ? entry.fromUtcMs : Date.now()), "yyyy-MM-dd HHmm") + ".csv"
    }
    // What a person was asked a file for.
    readonly property alias asked: own.what
    // Where to? fresh: they are not counted yet, for it was chosen in the graph's menu.
    function ask(what, fresh) {
        if (fresh)
            traces.countSavings()
        own.what = what
        dialog.selectedFile = dialog.currentFolder + "/" + encodeURIComponent(nameOf(what))
        dialog.open()
    }
    function begin(what, url) {
        const before = own.mine
        own.mine = true
        const why = traces.saveReadings(what, url)
        if (why.length > 0) {
            own.mine = before
            saving.said(why, "", "", true)
            return false
        }
        own.cancelled = false
        return true
    }
    function again() { return begin("again", Words.fileUrl(saver.file)) }
    function cancel() {
        own.cancelled = true
        saver.cancel()
    }
    function showInFolder() { Qt.openUrlExternally(Words.folderUrl(saver.file)) }

    QtObject {
        id: own
        property string what: ""
        // Begun here: a file the program saves through its history is the program's to speak of.
        property bool mine: false
        property bool cancelled: false
        function rows() { return saving.saver.rows === 1 ? qsTr("1 row") : qsTr("%1 rows").arg(Words.count(saving.saver.rows)) }
    }
    Connections {
        target: saving.saver
        ignoreUnknownSignals: true
        function onFinished(file, problem) {
            if (!own.mine)
                return
            own.mine = false
            const name = Words.fileName(file)
            if (problem.length === 0) {
                saving.said(qsTr("Every reading saved in %1: %2, %3.").arg(name).arg(own.rows()).arg(Words.size(saving.saver.bytes)),
                            qsTr("Show in folder"), "folder", false)
                if (saving.log)
                    saving.log.add(qsTr("%1 saved to %2").arg(own.rows()).arg(Words.desktopPath(file)), saving.source)
            } else if (own.cancelled) {
                saving.said(qsTr("Cancelled, nothing saved."), "", "", false)
            } else if (/no readings/.test(problem)) {
                saving.said(qsTr("There are no readings in it. Nothing was saved."), "", "", false)
            } else if (/recording or another database/.test(problem)) {
                // What is there stays as it was, so nothing is said of a rest, and the same place again is of no use.
                saving.said(qsTr("%1 was not saved: %2.").arg(name).arg(problem), qsTr("Give it another name"), "elsewhere", true)
            } else {
                const why = problem.charAt(0).toLowerCase() + problem.substring(1)
                saving.said(qsTr("%1 was not saved: %2. Nothing of it is left.").arg(name).arg(why), qsTr("Try again"), "again", true)
                if (saving.log)
                    saving.log.error(qsTr("%1 was not saved: %2").arg(name).arg(why), saving.source)
            }
        }
    }
    FileDialog {
        id: dialog
        objectName: "historySaveDialog"
        title: qsTr("Save every reading as CSV")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Comma-separated values (*.csv)")]
        defaultSuffix: "csv"
        // Where a person looks for it; then where the last one went.
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: saving.begin(own.what, selectedFile)
    }
}
