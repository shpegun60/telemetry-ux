// The live Plot (LP-1): values the device gives, as lines over the time of
// day, following the newest reading. A value is put on it from the
// Watchlist row's menu (Plot), a drop or "+ Value", and taken off by its
// chip's ×; a value the Watchlist does not hold is read for the Plot itself
// while reading runs (RD-1a). Readings stay in memory - the last ten minutes
// of every value read.
// Follow keeps the newest readings at the right edge; unticked, the picture
// holds still while reading goes on. 10 s, 1 min, 10 min or All choose the
// span and follow again; a drag moves the picture in time and values (its
// direction picks which), the wheel zooms the time, the arrows, + and - move
// it, and moving the time stops following; the chip in the corner says how
// far behind it is and follows again (End). A double-click or F fits all; a
// right drag zooms to a box and a right click opens the graph's menu. The
// cursor follows the pointer, snapped to a reading;
// its time shows under the axis and each chip shows its value there. A click
// or Enter pins a reference: the cursor then says the time since it, each
// chip its value's difference; Esc takes it away. The values fit what is in
// view, or the curve whose name was clicked; an up-or-down drag, Ctrl and the
// wheel, the wheel over the value labels, a drag there or Up and Down move
// them by hand, and Auto (A) - stacked, a lane's own Auto - fits them again.
// A chip's colour mark opens its settings - its
// colour, and the multiplier and offset it is drawn with (Trend's words) - and
// its menu (right-click) focuses it, shows its points or removes it; the
// graph's menu shows every curve's points. In a narrow dock the header gives
// way step by step (narrowStep), down to Follow's icon and "1 min ▾"; Back
// and Measure stay. The Trend (TR-2) draws a recorded run with it:
// `recording` gives it the run's words and rules, and the host's own controls
// take the ends of the header row. Presentation only:
// WatchTraces keeps the readings and TraceView draws them. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

FocusScope {
    id: plot
    // The Theme's roles for the controls on it, as ThemedPane has them: in a plain window
    // they would take the desktop's, dark letters on this dark ground.
    palette.window: Theme.surfaceWindow
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
    palette.alternateBase: Theme.surfaceAlternate
    palette.text: Theme.textPrimary
    palette.button: Theme.buttonFill
    palette.buttonText: Theme.textPrimary
    palette.highlight: Theme.stateSelected
    palette.highlightedText: Theme.selectedForeground
    palette.placeholderText: Theme.textMuted
    palette.mid: Theme.outline
    palette.midlight: Theme.buttonFill
    palette.light: Theme.buttonFillPressed
    // In a plain window what is chosen is filled with it: not the ground it stands on.
    palette.dark: headerColor.a > 0 ? Theme.stateSelected : Theme.surfaceBar
    palette.shadow: Theme.shadow
    palette.toolTipBase: Theme.surface
    palette.toolTipText: Theme.textPrimary
    // The Plot's data and its "+ Value": a PlotFeed. It defaults from
    // `provider`; a program that draws its own samples makes a PlotFeed over
    // a WatchTraces it appends to and sets this alone.
    property PlotFeed plot: provider && provider.plot ? provider.plot : null
    // The readings drawn: a WatchTraces. They default to the feed's; a host
    // with a WatchTraces and no feed (the history Plot, a recording) sets
    // this alone. Null shows nothing. One of several Plots on the same
    // readings (WatchTraces.newPlot) sets its own beside `provider`:
    // everything it adds is then drawn here and not on the provider's first.
    property WatchTraces traces: plot.plot ? plot.plot.traces : null
    // The provider, optional: it supplies `plot`, `drops` and `watch`.
    property var provider: null
    // The Watchlist that "Add to the Watchlist" (a drop, a curve's menu) fills: a WatchValues.
    property WatchValues watch: provider && provider.watch ? provider.watch : null
    // A drag from the Device tree: its plan and its effect (a TreeDrops). Null offers none.
    property TreeDrops drops: provider && provider.drops ? provider.drops : null
    // The host has several Plots: past 8 curves "+ Value" offers a new one for
    // what is typed (Ctrl+Enter), and newPlot(lines) asks the host for it, the
    // paths typed to be plotted there. False: nothing of it is shown. Both may
    // still change.
    property bool newPlotAvailable: false
    signal newPlot(var lines)
    // The feed and the drops of the Plot drawn here: `plot` and `drops`, or, where
    // `traces` are another Plot's than the feed's, that Plot's own; null where the
    // backend has none for it.
    QtObject {
        id: here
        readonly property bool first: !plot.plot || !plot.traces || plot.plot.traces === plot.traces
        readonly property PlotFeed feed: first ? plot.plot : plot.plot.forPlot(plot.traces)
        // Hours and days are looked at.
        readonly property bool byDays: plot.recording && plot.length > 0
        // Which of the long spans are offered: from the first, the second or the third on; -1 for the
        // short ones. By steps, for the length of a run that is written changes all the while.
        readonly property int spanScale: !byDays || plot.length <= 3600 ? -1 : plot.length > 14 * 86400 ? 2 : plot.length > 86400 ? 1 : 0
        // The seconds in view, All too.
        readonly property real inView: {
            if (!view.showAll)
                return view.spanSeconds
            view.rightUtcMs
            return plot.length
        }
        // "19 Dec", with the year where it is another.
        function dayText(ms) {
            const at = new Date(ms)
            return at.toLocaleDateString(Qt.locale(), at.getFullYear() === new Date().getFullYear() ? "d MMM" : "d MMM yyyy")
        }
        // Where one looks: at the reference, else the middle of what is in view; with all of it, its end.
        function lookedAt() {
            return view.referenceShown ? view.referenceUtcMs : view.showAll ? view.rightUtcMs - 1 : view.rightUtcMs - view.spanSeconds * 500
        }
        // The day of a time, from midnight to midnight.
        function showDay(ms, turned) {
            const at = new Date(ms), day = at.getDate() + (turned || 0)
            view.showBetween(new Date(at.getFullYear(), at.getMonth(), day).getTime(), new Date(at.getFullYear(), at.getMonth(), day + 1).getTime())
        }
        readonly property bool wholeDay: {
            if (!byDays || view.showAll)
                return false
            const till = new Date(view.rightUtcMs + 500), from = new Date(view.rightUtcMs - view.spanSeconds * 1000 + 500)
            return till.getHours() + till.getMinutes() + from.getHours() + from.getMinutes() === 0 && Math.abs(view.spanSeconds - 86400) < 3700
        }
        readonly property var longSpans: [
            { seconds: 60, text: qsTr("1 min"), name: qsTr("One minute") },
            { seconds: 600, text: qsTr("10 min"), name: qsTr("Ten minutes") },
            { seconds: 3600, text: qsTr("1 h"), name: qsTr("One hour") },
            { seconds: 86400, text: qsTr("1 day"), name: qsTr("One day, from midnight to midnight") },
            { seconds: 604800, text: qsTr("1 week"), name: qsTr("Seven days") },
            { seconds: 0, text: qsTr("All"), name: qsTr("The whole run") }
        ]
        // One of the spans. A run still written keeps its newest in view; of one that is over
        // it is the part one looks at, and a day is a day.
        function chooseSpan(seconds) {
            if (!byDays || seconds === 0 || (plot.writing && view.following)) {
                view.choosePreset(seconds)
                return
            }
            const middle = lookedAt()
            if (seconds === 86400) {
                showDay(middle)
                return
            }
            const right = view.showAll && !view.referenceShown ? middle + 1 : middle + seconds * 500
            view.showBetween(right - seconds * 1000, right)
        }
        function chosen(seconds) {
            if (seconds === 86400 && byDays && !(plot.writing && view.following))
                return wholeDay
            return seconds === 0 ? view.showAll : !view.showAll && Math.abs(view.spanSeconds - seconds) < 0.5
        }
        // The part before or after: a day where a day is shown.
        function turn(direction) {
            if (wholeDay) {
                showDay(view.rightUtcMs - view.spanSeconds * 500, direction)
                return
            }
            const span = inView * 1000, right = view.rightUtcMs + direction * span
            view.showBetween(right - span, right)
        }
        // The place of an item of the graph's menu.
        function placeOf(item) {
            for (let i = 0; i < graphMenu.count; ++i)
                if (graphMenu.itemAt(i) === item)
                    return i
            return graphMenu.count
        }
        function sayReference() {
            if (view.referenceShown)
                plot.tell(qsTr("Reference at %1. Shift+Left and Shift+Right move the cursor; Shift+Enter puts the end there.").arg(plot.clockText(view.referenceUtcMs)), "find")
        }
        // "Temperature" of "room/Temperature", where no two curves would be called the same.
        function leafOf(path) { return path.replace(/^.*[/]/, "") }
        readonly property bool leavesDiffer: new Set(plot.plotted.map(path => leafOf(path))).size === plot.plotted.length
        // A recording seen past the day it began on: a time says its day.
        readonly property bool dated: plot.recording && view.originUtcMs > 0 && view.rightUtcMs > 0
                                      && new Date(view.originUtcMs).toDateString() !== new Date(view.rightUtcMs).toDateString()
        readonly property TreeDrops drops: {
            const own = plot.drops && plot.traces ? plot.drops.forPlot(plot.traces) : null
            return own ? own : first ? plot.drops : null
        }
        // Who writes a recording's readings into a file, for a long one has more than are drawn.
        readonly property ValuesSaver saver: plot.traces ? plot.traces.saver : null
        readonly property bool saving: saver !== null && saver.saving >= 0
        // What is over at once is not shown to go on.
        property bool savingShown: false
        property bool cancelled: false
        // It was begun here, and what is said of it is said here: a host that saves says its own.
        property bool mine: false
        function nameOf(file) { return String(file).replace(/^.*[\\/]/, "") }
        onSavingChanged: {
            savingShown = false
            if (saving && mine) {
                cancelled = false
                savingLate.restart()
            } else {
                savingLate.stop()
            }
        }
        // Who lists what is typed in "+ Value" and says what Enter does: the provider,
        // for its first Plot; for another of its Plots that Plot's feed, however the
        // host gave it. A feed of the program's own leaves it to the provider.
        readonly property var source: {
            const theirs = plot.provider ? plot.provider.plot : null
            if (!plot.provider)
                return feed
            if (!theirs || !plot.traces || theirs.traces === plot.traces)
                return plot.provider
            return theirs.forPlot(plot.traces) || plot.provider
        }
        function roomRefusal(count) {
            return qsTr("Can't plot %L1 values: this Plot has %L2 free curves of its %L3.")
                       .arg(count).arg(plot.traceLimit - plot.plotted.length).arg(plot.traceLimit)
        }
        // Why Device tree paths cannot join the Watchlist and be drawn from there,
        // with no feed that plots them; empty when they can. Asked before the first
        // of them is added: all or nothing, the Watchlist too.
        function watchRefusal(paths) {
            if (!plot.watch)
                return qsTr("Add these to the Watchlist first; the Plot draws what the Watchlist reads.")
            let joins = 0, taken = 0, why = ""
            // A path under another picked one counts once.
            for (const path of paths.filter(path => !paths.some(at => at !== path && isUnder(path, at)))) {
                const said = plot.watch.checkPath(path)
                if (said.status === "error") {
                    why = why || said.message || ""
                    // A list with no room for them all; a Command alone is left out.
                    if (said.adds > 0)
                        return why
                    continue
                }
                ++taken
                joins += said.adds || 0
            }
            if (taken === 0)
                return why
            const watched = valuesUnder(paths)
            joins += watched.filter(path => !plot.traces.isPlotted(path)).length
            // A curve that is here already, though the Watchlist does not read it, is
            // new to the Watchlist and takes no place here.
            for (const path of plot.plotted)
                if (watched.indexOf(path) < 0 && paths.some(at => path === at || isUnder(path, at)))
                    joins -= plot.watch.checkPath(path).adds || 0
            return joins > plot.traceLimit - plot.plotted.length ? roomRefusal(joins) : ""
        }
        // The Watchlist's values under what was dropped, as it names them and the
        // Plot keys them: every group, the endpoint, the member
        // (group/…/endpoint.member[i]). Made again from a row's group and name, a
        // nested group's own "/" came out escaped as a name's.
        function valuesUnder(paths) {
            return plot.watch.paths().filter(path => paths.some(at => path === at || isUnder(path, at)))
        }
        function isUnder(path, at) {
            return path.startsWith(at + "/") || path.startsWith(at + ".") || path.startsWith(at + "[")
        }
    }
    // "+ Value" is offered: a live Plot over a feed that plots paths.
    readonly property bool adds: !recording && !!here.feed && here.feed.canAdd
    // Insert with the Plot focused, or a host's command: "+ Value" opens.
    function addValue() {
        if (adds)
            addChip.begin()
        return adds
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Insert && event.modifiers === Qt.NoModifier && plot.addValue())
            event.accepted = true
    }
    // The measurements (analysis, M): a table of every curve over the time
    // in view, or from the reference to the end, in place of the chips.
    property bool measuring: false
    // A recorded run (TR-2, the Trend) rather than what the Watchlist reads:
    // its words say so - × leaves the recording as it is, the axis counts
    // from the run's start - a chip with no cursor gives the reading at the
    // right edge of the view, nothing is dropped on it, and Follow is offered
    // only while the run is still being written. The header gives way in a
    // narrow dock as the live Plot's does (narrowStep), and the chips keep to
    // one row in a short one.
    property bool recording: false
    property bool writing: false
    // The curves are the program's: nothing is dropped on the Plot and none is
    // taken off; their looks, the view and Measure stay the person's.
    property bool curvesFixed: false
    readonly property bool followable: !recording || writing
    // "today 22:26": the run, for the graph's name to a screen reader.
    property string runName: ""
    // The host's own controls at either end of the header row: the Trend's
    // run and + Value before Follow, its tag after Measure. The leading ones
    // keep their width while the Plot's own give way; the trailing ones give
    // way after Follow's icon, before the axis' words (narrowStep).
    property alias leading: leadingSlot.data
    property alias trailing: trailingSlot.data
    // For a host whose controls stand on two lines where it is narrow, and that has lines
    // of its own under the first: false, and the row begins with the Plot's own controls; the
    // lines, and whether there are any; the ground of the first row with a hairline under it,
    // transparent for none; and what the end of the row needs while it is out of sight, -1 for
    // what stands there. All may still change.
    property bool leadingShown: true
    property alias below: belowSlot.data
    property bool belowShown: false
    property color headerColor: "transparent"
    property real trailingWidth: -1
    // The seconds of all that is recorded where hours and days are looked at: the spans follow
    // them, of a run that is over they are the part one looks at, every time says its day, a day
    // under the graph shows the whole of it (D, Page Up, Page Down), and a value stands on a chip
    // only while it is of a time that is said. 0: a minute's plot, as the live one. May still change.
    property real length: 0
    // A narrow place: a chip has its value's short name where they differ, and no ×. May still
    // change.
    property bool briefChips: false
    // What the graph's menu saves of a recording, in the place of "Save values as CSV…": {what,
    // text} each; and that one was chosen. May still change.
    property var savings: []
    signal savingRequested(string what)
    // A way out beside the message: "Show the whole run". May still change.
    property string messageLink: ""
    signal messageLinkClicked()
    // What the graph says with nothing plotted, while the plotted values have
    // no readings yet, and over the graph when the host has something to say
    // ("No readings here").
    property string emptyText: !traces ? qsTr("Connect to a device to plot its values.")
                             : adds || here.drops ? qsTr("Add a value from the Device tree or the Watchlist to plot it.")
                                                  : qsTr("Add a value from the Watchlist to plot it.")
    property string emptyHint: qsTr("Right-click a row and choose Plot, press Ctrl+P, or drag rows here.")
    property string waitingText: plotted.length === 1 ? qsTr("Waiting for the first reading of %1…").arg(plotted[0])
                                                      : qsTr("Waiting for the first readings…")
    property string message: ""
    // A recorded run below 400 px of height: the chips keep to one row and
    // scroll.
    readonly property bool oneChipRow: recording && height < 400
    // A time as the axis counts it: "17.911 s from run start", or the time of
    // day.
    function axisWords(ms) {
        return view.fromStart ? qsTr("%1 from run start").arg(sinceText(ms - view.originUtcMs)) : clockText(ms)
    }
    // "62.4 %"
    function percentText(share) {
        return qsTr("%1 %").arg((share * 100).toFixed(1))
    }
    // A state's row: "true 62.4 % of the time · 14 changes", or each state's
    // share, the largest first.
    function sharesText(stats) {
        if (!stats || !stats.shares || stats.shares.length === 0)
            return qsTr("No readings in this range")
        const changes = stats.changes === 1 ? qsTr("1 change") : qsTr("%L1 changes").arg(stats.changes)
        if (stats.shares.length <= 2 && stats.shares.some(s => s.name === "true")) {
            const yes = stats.shares.find(s => s.name === "true")
            return qsTr("true %1 of the time · %2").arg(percentText(yes ? yes.share : 0)).arg(changes)
        }
        return stats.shares.slice(0, 4).map(s => s.name + " " + percentText(s.share)).join(" · ") + " · " + changes
    }
    // What the last drop, copy, save or find did. "Copied …", "Saved …" and
    // a find that found nothing leave after 5 s, and a find that found its
    // change takes a find's words away; a refusal, and a file that could not
    // be written, stay until ×.
    property string notice: ""
    // How the notice leaves: "done" and "find" after 5 s, "refusal" by ×.
    property string noticeKind: ""
    function tell(words, kind) {
        noticeKind = kind
        notice = words
        noticeTimer.restart()
    }
    // One timer, started again by every notice.
    Timer {
        id: noticeTimer
        interval: 5000
        onTriggered: {
            if (plot.noticeKind !== "refusal")
                plot.notice = ""
        }
    }
    // A second unit joining an unstacked Plot is said once (VL-3f P3); the
    // layout stays the user's - it never stacks by itself.
    property bool unitsMixedSaid: false
    Connections {
        target: view
        function onDrawn() {
            const mixed = view.axisUnits.length > 1 && !view.stacked
            if (mixed && !plot.unitsMixedSaid) {
                plot.unitsMixedSaid = true
                plot.tell(qsTr("The numbers are in different units: %1. Stack them (L) to give each its own scale.")
                              .arg(view.axisUnits.join(", ")), "done")
            } else if (!mixed && view.axisUnits.length <= 1) {
                plot.unitsMixedSaid = false
            }
        }
    }
    Connections {
        target: view
        function onFindFailed(words) { plot.tell(words, "find") }
        // What was said of the reference has been done.
        function onCursorChanged() {
            if (here.byDays && view.endShown && plot.noticeKind === "find")
                plot.notice = ""
        }
        function onChangeFound() {
            if (plot.noticeKind === "find")
                plot.notice = ""
        }
    }
    // Each number in a lane of its own (L, the graph's menu): the Plot's
    // setting, kept with its look and one step to undo. Only while every lane
    // can be 40 px tall; otherwise it says why and changes nothing.
    readonly property string stackRefusal: qsTr("Too many numbers to stack at this height. Make the Plot taller or remove a curve.")
    function toggleStack() {
        if (!plot.traces)
            return
        if (!plot.traces.stacked && !view.stackFits) {
            plot.tell(plot.stackRefusal, "find")
            return
        }
        plot.traces.stacked = !plot.traces.stacked
    }
    // The graph with its table or chips, as shown, onto the clipboard: not
    // the toolbar, the notice or the pointer's cursor; the reference, the
    // end and their chips stay.
    function copyPicture() {
        view.hideCursor()
        plotPicture.grabToImage(result => {
            if (Clipboard.setImage(result.image))
                plot.tell(qsTr("Copied the picture."), "done")
            else
                plot.tell(qsTr("The picture could not be copied."), "refusal")
        })
    }
    // The readings in view, for a spreadsheet: tabs, this PC's decimal sign. Of a
    // long recorded view they are not every one (TraceView.measureRange), and what
    // is said here says so.
    function copyValues() {
        const readings = view.readingsInRange(), held = view.measureRange().held || ""
        Clipboard.setText(view.valuesText(false))
        if (held.length > 0)
            tell((readings > view.copyRowLimit ? qsTr("Copied the first %L1 of %L2 rows: %3.").arg(view.copyRowLimit).arg(readings).arg(held)
                                               : qsTr("Copied %1.").arg(held)) + " " + qsTr("Zoom in for every reading."), "done")
        else if (readings > view.copyRowLimit)
            tell(qsTr("Copied only the first %L1 of %L2 readings of %L3 values; Save values writes them all.")
                     .arg(view.copyRowLimit).arg(readings).arg(plotted.length), "done")
        else
            tell(qsTr("Copied %L1 readings of %L2 values.").arg(readings).arg(plotted.length), "done")
    }
    // "plot 2026-11-15 12-04-31.csv"
    function csvName() {
        return "plot " + Qt.formatDateTime(new Date(), "yyyy-MM-dd HH-mm-ss") + ".csv"
    }
    // Of a recording every reading, as its file has them: in the background when they are many,
    // and what is said comes when they are there. Of the live Plot those it keeps.
    function saveValuesTo(url) {
        if (here.saver) {
            const before = here.mine
            here.mine = true
            const refused = view.saveRecorded(url)
            if (refused.length > 0) {
                here.mine = before
                tell(refused, "refusal")
            }
            return refused.length === 0
        }
        const readings = view.readingsInRange(), why = view.saveValues(url)
        if (why.length > 0)
            tell(why, "refusal")
        else
            tell(qsTr("Saved %L1 readings of %L2 values to %3.").arg(readings).arg(plotted.length).arg(here.nameOf(url)), "done")
        return why.length === 0
    }
    Timer {
        id: savingLate
        interval: 300
        onTriggered: here.savingShown = true
    }
    Connections {
        target: here.saver
        ignoreUnknownSignals: true
        function onFinished(file, problem) {
            if (!here.mine)
                return
            here.mine = false
            if (problem.length === 0)
                plot.tell(qsTr("Saved %L1 readings of %L2 values to %3.").arg(here.saver.rows).arg(plot.plotted.length).arg(here.nameOf(file)), "done")
            else if (here.cancelled)
                plot.tell(problem + ".", "done")
            else
                plot.tell(qsTr("%1 was not saved: %2.").arg(here.nameOf(file)).arg(problem), "refusal")
        }
    }
    FileDialog {
        id: saveDialog
        objectName: "plotSaveDialog"
        title: view.referenceShown && view.endShown ? qsTr("Save the values from the reference to the end")
                                                    : qsTr("Save the values in view")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Comma-separated values (*.csv)")]
        defaultSuffix: "csv"
        onAccepted: plot.saveValuesTo(selectedFile)
    }
    // What a drop would do (section 16), for the frame before the release:
    // {refused, words}. From the Device tree the provider expands what was
    // picked at any depth; from the Watchlist the values are its rows. All
    // or nothing: more values than free curves refuse the drop and leave
    // the Watchlist untouched.
    // count: the new curves a drop it takes would draw (DD-1's landing chips).
    function dropPlan(payload) {
        if (payload && payload.from === "device" && Array.isArray(payload.items) && here.drops) {
            const plan = here.drops.plan(payload.items, "plot")
            const refused = plan.status !== "ok"
            return { refused: refused, words: refused ? plan.refusal : plan.words, count: refused ? 0 : plan.count || 0 }
        }
        const paths = payload && payload.paths ? Array.from(payload.paths) : []
        if (!traces || paths.length === 0)
            return { refused: true, words: "", count: 0 }
        if (payload.from === "device") {
            const why = adds ? "" : here.watchRefusal(paths)
            return { refused: why.length > 0, words: why.length > 0 ? why : dropWords(payload), count: why.length > 0 ? 0 : paths.length }
        }
        const fresh = paths.filter(path => !traces.isPlotted(path))
        const room = traceLimit - plotted.length
        if (fresh.length === 0)
            return { refused: true, count: 0, words: paths.length === 1 ? qsTr("%1 is on the Plot already.").arg(paths[0])
                                                                        : qsTr("These %L1 values are on the Plot already.").arg(paths.length) }
        if (fresh.length > room)
            return { refused: true, count: 0, words: here.roomRefusal(fresh.length) }
        return { refused: false, words: dropWords(payload), count: fresh.length }
    }
    // The colours the next count curves take: the free palette places, in order.
    function nextColors(count) {
        const used = {}
        if (traces)
            for (const path of plotted)
                used[traces.colorIndex(path)] = true
        const out = []
        for (let place = 0; place < curveColors.length && out.length < count; ++place)
            if (!used[place])
                out.push(curveColors[place])
        return out
    }
    readonly property int traceLimit: 16
    // The chips a drop is about to add settle in (DD-1): from the count now on, for a moment.
    property int settleFrom: 1 << 30
    property double settleUntil: 0
    function dropPaths(payload) {
        settleFrom = plotted.length
        settleUntil = Date.now() + 600
        // Rows picked in the Device tree: the provider plots them, as one
        // step; its own reader reads what the Watchlist does not.
        if (payload && payload.from === "device" && Array.isArray(payload.items) && here.drops) {
            const result = here.drops.drop(payload.items, "plot")
            const words = result.message || result.refusal || ""
            if (result.status !== "ok" || !(result.added > 0)) {
                tell(words, "refusal")
                return false
            }
            notice = ""
            if (words.length > 0)
                tell(words, "plotted")
            return true
        }
        // Any list of paths: an array from a drop's JSON, or a host's list.
        const dropped = payload && payload.paths ? Array.from(payload.paths) : []
        if (!traces || dropped.length === 0)
            return false
        let values = dropped
        // Device tree paths: the provider plots them and reads what the
        // Watchlist does not (RD-1a); without a feed that adds, they join the
        // Watchlist first, as before.
        if (payload.from === "device" && adds) {
            const result = here.feed.addPaths(dropped)
            const words = result.message || result.refusal || ""
            if (result.status !== "ok" || !(result.added > 0)) {
                tell(words, "refusal")
                return false
            }
            notice = ""
            if (words.length > 0)
                tell(words, "plotted")
            return true
        }
        if (payload.from === "device") {
            const why = here.watchRefusal(dropped)
            if (why.length > 0) {
                tell(why, "refusal")
                return false
            }
            const joined = watch.addPaths(dropped)
            if (joined.status !== "ok" && joined.message) {
                tell(joined.message, "refusal")
                return false
            }
            values = here.valuesUnder(dropped)
        }
        // Text is passed over and counted; the rest go on as one step of the
        // history - all of them or none, never cut at the sixteenth curve.
        const fresh = values.filter(path => !traces.isPlotted(path))
        if (fresh.length > traceLimit - plotted.length) {
            tell(here.roomRefusal(fresh.length), "refusal")
            return false
        }
        const texts = fresh.filter(path => traces.refusal(path).length > 0).length
        const result = traces.plotMany(fresh.filter(path => traces.refusal(path).length === 0))
        const added = result.added, refusal = result.refusal
        const textWords = texts === 0 ? ""
                        : values.length === 1 ? traces.refusal(values[0])
                        : texts === 1 ? qsTr("1 of %L1 values is text and was not plotted.").arg(values.length)
                        : qsTr("%L1 of %L2 values are text and were not plotted.").arg(texts).arg(values.length)
        const words = [refusal, textWords].filter(part => part.length > 0).join(" ")
        if (words.length > 0)
            tell(words, "refusal")
        else if (values.length === 0)
            tell(qsTr("Nothing here can be plotted: the Plot draws values the Watchlist reads."), "refusal")
        else if (added === 0)
            tell(values.length === 1 ? qsTr("%1 is on the Plot already.").arg(values[0])
                                     : qsTr("These %L1 values are on the Plot already.").arg(values.length), "refusal")
        else
            notice = ""
        return added > 0
    }
    // What a drop will do, said while a drag is over the Plot. A Device tree
    // branch holds every value under it - often more than the sixteen curves
    // the Plot draws - so it says so.
    function dropWords(payload) {
        const paths = payload && payload.paths ? Array.from(payload.paths) : []
        if (paths.length === 0)
            return ""
        // Without a feed that adds, a Device tree's values join the Watchlist first.
        if (payload.from === "device" && !adds)
            return paths.length === 1 ? qsTr("Drop to add %1 to the Watchlist and plot it").arg(paths[0])
                                      : qsTr("Drop to add %L1 to the Watchlist and plot them").arg(paths.length)
        return paths.length === 1 ? qsTr("Drop to plot %1").arg(paths[0]) : qsTr("Drop to plot %L1 values").arg(paths.length)
    }
    // The curves' colours, by palette place (WatchTraces.colorIndex).
    property var curveColors: ["#58a6ff", "#f3b562", "#56c8a0", "#d49bff", "#ff7e8f", "#62d4e6", "#d8ce67", "#a3b8cc",
                           "#9cc3ff", "#e98b55", "#a5d98c", "#ed9fce", "#b6a0ef", "#7ac7c4", "#cfaa85", "#c7cdd5"]
    property alias following: view.following
    property alias spanSeconds: view.spanSeconds
    readonly property var plotted: traces ? traces.plotted : []
    // Nothing moves (DD-1): Windows' "Animation effects", or the host's choice.
    property bool reducedMotion: Motion.reduced
    readonly property alias view: view
    // The chips read their values four times a second, however fast the
    // readings come.
    property int shownTick: 0
    Timer {
        interval: 250
        repeat: true
        running: plot.visible && plot.plotted.length > 0
        onTriggered: plot.shownTick++
    }
    // Plotted, but nothing read yet for any of them. Looked at again when the words for it change,
    // or a host that has read all would say for a tick that there was nothing.
    readonly property bool waiting: {
        plot.shownTick
        plot.waitingText
        if (!traces || plotted.length === 0)
            return false
        for (const path of plotted)
            if (traces.count(path) > 0)
                return false
        return true
    }
    // It is said a frame later: a host's words are true a turn after the values are plotted, and
    // what is read at once needs none.
    Timer { id: waitingWords; interval: 20; running: plot.waiting }
    // "UTC+01:00": this PC's offset at the time in view, for the time axis' tooltip; both where the clocks change in it.
    function utcOffset() {
        const at = ms => {
            const minutes = -new Date(ms).getTimezoneOffset()
            const whole = Math.abs(minutes)
            return "UTC" + (minutes < 0 ? "−" : "+") + String(Math.floor(whole / 60)).padStart(2, "0") + ":" + String(whole % 60).padStart(2, "0")
        }
        const right = view.rightUtcMs > 0 ? view.rightUtcMs : Date.now()
        const from = at(right - here.inView * 1000), till = at(right)
        return from === till ? till : qsTr("%1, then %2").arg(from).arg(till)
    }
    // The spans the header offers; keys 1 to 4 choose them on the graph.
    readonly property var spans: here.spanScale >= 0 ? here.longSpans.slice(here.spanScale, here.spanScale + 3).concat(here.longSpans.slice(5)) : [
        { seconds: 10, text: qsTr("10 s"), name: qsTr("Last 10 seconds") },
        { seconds: 60, text: qsTr("1 min"), name: qsTr("Last minute") },
        { seconds: 600, text: qsTr("10 min"), name: qsTr("Last 10 minutes") },
        { seconds: 0, text: qsTr("All"), name: plot.recording ? qsTr("The whole run") : qsTr("Everything kept") }
    ]
    // "10 s", or a span zoomed to by hand: "0.5 s", "48 s", "12 min", "1.5 h".
    function spanWords() {
        const chosen = spans.concat(here.byDays ? here.longSpans : []).find(span => here.chosen(span.seconds))
        if (chosen)
            return chosen.text
        const seconds = view.spanSeconds
        if (here.byDays && seconds >= 172800)
            return qsTr("%1 days").arg(Number((seconds / 86400).toPrecision(2)))
        if (seconds < 10)
            return qsTr("%1 s").arg(Number(seconds.toPrecision(2)))
        if (seconds < 120)
            return qsTr("%1 s").arg(Math.round(seconds))
        if (seconds < 3600)
            return qsTr("%1 min").arg(Math.round(seconds / 60))
        return qsTr("%1 h").arg(Number((seconds / 3600).toPrecision(2)))
    }
    // What gives way as the Plot narrows, in this order: the zoom buttons (the
    // wheel, + and - still zoom); then the spans, folded into one button that
    // shows the span, "10 s ▾", the four in its menu (1 to 4 still choose);
    // then Follow, as its icon (End still follows); then the host's trailing
    // controls; and last the time axis' words, "Clock ▾" or "Start ▾". Back
    // and Measure always stay, and the host's leading controls keep their
    // width until everything else has given way. Measured from the controls,
    // as the Watchlist's toolbar is, so it holds at any zoom and in any
    // style: 0 is the whole header, 4 everything given way.
    readonly property real headerRoom: width - 2 * Type.padding
    // The host's slots: the leading at its own width, the trailing while it
    // holds something to show.
    readonly property real leadingNeeds: leadingSlot.visible ? leadingSlot.implicitWidth + Type.groupSpacing : 0
    readonly property real trailingNeeds: {
        // Out of sight a slot keeps the width it had: the host says what it needs now.
        const width = trailingWidth >= 0 ? trailingWidth : trailingSlot.implicitWidth
        return width > 0 ? Type.groupSpacing + width : 0
    }
    // Where the host's state stands at the end of the row, it is not to be what has gone for
    // good: what has room is asked anew when it, or Follow, has come or gone.
    onTrailingNeedsChanged: if (here.byDays) Qt.callLater(retakeNarrowStep)
    onFollowableChanged: if (here.byDays) Qt.callLater(retakeNarrowStep)
    function headerNeeds(followWidth, spanWidth, zoom, trailing) {
        const gap = Type.groupSpacing
        return leadingNeeds + (followable ? followWidth + gap : 0) + spanWidth + gap
               + (zoom ? zoomOut.implicitWidth + gap + zoomIn.implicitWidth + gap : 0)
               + back.implicitWidth + gap + (measureToggle.visible ? gap + measureToggle.implicitWidth : 0)
               + (trailing ? trailingNeeds : 0)
    }
    // The header with everything given way: narrower than this, it is cut.
    readonly property real headerMinimum: headerNeeds(followIcon.implicitWidth, spanButton.implicitWidth, false, false)
    // With Follow's icon, the trailing controls still there.
    readonly property real headerCompact: headerNeeds(followIcon.implicitWidth, spanButton.implicitWidth, false, true)
    // The step the controls need now; narrowStep is the step shown.
    readonly property int narrowNeed: {
        if (headerRoom >= headerNeeds(follow.implicitWidth, presets.implicitWidth, true, true))
            return 0
        if (headerRoom >= headerNeeds(follow.implicitWidth, presets.implicitWidth, false, true))
            return 1
        const folded = headerNeeds(follow.implicitWidth, spanButton.implicitWidth, false, true)
        if (headerRoom >= folded)
            return 2
        // The axis gives back its words last: once Follow is an icon, as the
        // header comes within what the shorter words save of its narrowest,
        // and not before the trailing controls have gone.
        const brief = Math.min(folded - 1, headerMinimum + axisSaving, trailingNeeds > 0 ? headerCompact : Infinity)
        return headerRoom >= brief ? 3 : 4
    }
    // The trailing controls give way once Follow is an icon and they no
    // longer fit beside it.
    readonly property bool trailingNeedsToGo: narrowNeed >= 3 && headerRoom < headerCompact
    // What is shown folds at once when the controls no longer fit, but
    // unfolds only when the Plot's own width changes. A host's words that
    // change as it works ("5 reads not saved"), or Follow coming and going,
    // would otherwise fold and unfold the spans on every change near a
    // threshold, and the header row and the chips under it would jump.
    // Ordered as one scale: step 3 with the trailing controls, step 3
    // without them, step 4.
    property int narrowStep: 0
    property bool trailingGivesWay: false
    function takeNarrowStep(always) {
        const need = 2 * narrowNeed + (trailingNeedsToGo ? 1 : 0)
        if (always || need > 2 * narrowStep + (trailingGivesWay ? 1 : 0)) {
            narrowStep = narrowNeed
            trailingGivesWay = trailingNeedsToGo
        }
    }
    function retakeNarrowStep() {
        takeNarrowStep(true)
    }
    onNarrowNeedChanged: takeNarrowStep(false)
    onTrailingNeedsToGoChanged: takeNarrowStep(false)
    // After the bindings that hang on the width have settled.
    onHeaderRoomChanged: Qt.callLater(retakeNarrowStep)
    Component.onCompleted: retakeNarrowStep()
    // Once more as the start-up settles: fonts, styles and the host's slots
    // arrive after completion.
    Timer {
        interval: 300
        running: true
        onTriggered: plot.retakeNarrowStep()
    }
    readonly property real axisSaving: {
        void axisMetrics.font
        const width = words => Math.max(...words.map(word => axisMetrics.advanceWidth(word + " ▾")))
        const full = [qsTr("Time of day"), here.byDays ? qsTr("From the start of the run") : recording ? qsTr("From run start (s)") : qsTr("From start")]
        return Math.max(0, width(full) - width([qsTr("Clock"), qsTr("Start")]))
    }
    // The graph's least height: the legend and the table scroll before it
    // shrinks below this.
    readonly property real graphMinimumHeight: 6 * Type.rowHeight
    implicitWidth: 480
    implicitHeight: 280

    // A reading as the chip shows it: a whole number whole, else up to six
    // significant digits; nothing read yet, a dash.
    // "12 s", "1:12", "1:02:03": how far behind the newest reading.
    function behindText(seconds) {
        const whole = Math.round(seconds)
        if (whole < 60)
            return qsTr("%1 s").arg(whole)
        const h = Math.floor(whole / 3600), m = Math.floor(whole % 3600 / 60), sec = whole % 60
        const two = n => String(n).padStart(2, "0")
        return h > 0 ? "%1:%2:%3".arg(h).arg(two(m)).arg(two(sec)) : "%1:%2".arg(m).arg(two(sec))
    }
    // The same, in words for a screen reader.
    function behindWords(seconds) {
        const whole = Math.round(seconds)
        const m = Math.floor(whole / 60), sec = whole % 60
        if (m === 0)
            return qsTr("%Ln seconds", "", sec)
        return sec === 0 ? qsTr("%Ln minutes", "", m)
                         : qsTr("%1 %2").arg(qsTr("%Ln minutes", "", m)).arg(qsTr("%Ln seconds", "", sec))
    }
    // A line drawn at x is on the plot area: lines sit on whole pixels, so
    // one on the newest reading may be half a pixel past its right edge.
    function onPlot(x) {
        return x >= view.plotArea.left - 1 && x <= view.plotArea.right + 1
    }
    // The cursor is in the picture: the chips show their values there. Once
    // its reading scrolls out they go back to the newest.
    readonly property bool cursorInView: view.cursorShown && plot.onPlot(view.cursorX)
    // "×100 +0.5": how a curve is drawn when not as read; empty when it is.
    function transformText(k, b) {
        if (k === 1 && b === 0)
            return ""
        const parts = []
        if (k !== 1)
            parts.push("×" + String(k).replace("-", "−"))
        if (b !== 0)
            parts.push((b < 0 ? "−" : "+") + String(Math.abs(b)))
        return parts.join(" ")
    }
    // "12:04:31.250": a time on this PC's clock, always to the millisecond; "23 Dec 12:04:31.250"
    // in a recording of several days.
    function clockText(ms) {
        const at = new Date(ms)
        // By days the thousandths only where they are seen.
        if (here.byDays)
            return here.dayText(ms) + " " + Qt.formatTime(at, here.inView < 120 ? "HH:mm:ss.zzz" : "HH:mm:ss")
        const time = Qt.formatTime(at, "HH:mm:ss.zzz")
        return here.dated ? at.toLocaleDateString(Qt.locale(), "d MMM") + " " + time : time
    }
    // "17.911 s", "1:12.250", "1:02:03.500": the time since reading started.
    function sinceText(ms) {
        const sign = ms < 0 ? "−" : ""
        const whole = Math.abs(ms) / 1000
        if (whole < 60)
            return qsTr("%1 s").arg(sign + whole.toFixed(3))
        const h = Math.floor(whole / 3600)
        const m = Math.floor(whole / 60) % 60
        const s = (whole % 60).toFixed(3).padStart(6, "0")
        return h > 0 ? sign + h + ":" + String(m).padStart(2, "0") + ":" + s : sign + m + ":" + s
    }
    // "1.250 s", "1:12.250", "1:02:03.500": the time between the reference and the cursor.
    function spanText(ms) { return sinceText(ms) }
    // "12.4 s", "1:12": how long before the newest reading the cursor is.
    function agoText(seconds) {
        return seconds < 60 ? qsTr("%1 s").arg(seconds.toFixed(1)) : behindText(seconds)
    }
    // "+0.12", "−3": a difference, signed.
    function deltaText(value) { return texts.delta(value, "") }
    // How a number of a value is drawn: with as many digits after the point as its device says, or else with six digits.
    QtObject {
        id: texts
        readonly property bool told: !!plot.traces && typeof plot.traces.drawnText === "function"
        // -1 where the device says nothing.
        function decimals(path) {
            plot.traces ? plot.traces.appearanceRevision : 0
            return told && path.length > 0 ? plot.traces.decimals(path) : -1
        }
        function dashed(text) { return text.startsWith("-") ? "−" + text.substring(1) : text }
        // A reading, and all of it for the tooltip: "" where that is what is drawn.
        function reading(value, path) {
            const drawn = decimals(path) >= 0 && value !== undefined && value !== null ? plot.traces.drawnText(path, value) : ""
            return drawn.length > 0 ? dashed(drawn) : plot.valueText(value)
        }
        function whole(value, path) {
            return decimals(path) >= 0 && value !== undefined && value !== null ? dashed(plot.traces.wholeText(path, value)) : ""
        }
        // What two readings are apart: to one decimal more than they have, and never nothing where it is something.
        function apart(value, path) {
            const count = decimals(path)
            const text = count >= 0 && value !== undefined && value !== null && !isNaN(value) ? plot.fixedText(value, count + 1) : ""
            return text.length > 0 && (value === 0 || Number(text.replace("−", "-")) !== 0) ? text : plot.valueText(value)
        }
        function delta(value, path) {
            if (value === undefined || value === null || isNaN(value))
                return "–"
            return (value < 0 ? "−" : "+") + apart(Math.abs(value), path)
        }
    }
    // The decimals a number's text shows: "4.95" 2, "−100" 0; -1 for one in
    // powers of ten ("1e-7") or none ("–").
    function decimalsOf(text) {
        if (!/^[−-]?\d+(\.\d+)?$/.test(text))
            return -1
        const at = text.indexOf(".")
        return at < 0 ? 0 : text.length - at - 1
    }
    // value to so many decimals, with the typographic minus and never "−0.0".
    function fixedText(value, decimals) {
        if (value === undefined || value === null || isNaN(value))
            return "–"
        let text = value.toFixed(decimals)
        if (Number(text) === 0)
            text = text.replace("-", "")
        return text.startsWith("-") ? "−" + text.substring(1) : text
    }
    // Where a chip of width w for the line at lineX sits under the axis:
    // centred on its line, else beside a chip it would cover, 4 px apart -
    // the free place nearest the centre.
    function chipX(lineX, w, bound, others) {
        const centred = Math.max(0, Math.min(bound - w, lineX - w / 2))
        const gap = 4
        const shown = others.filter(other => other.visible)
        const free = at => at >= 0 && at + w <= bound
                           && shown.every(other => at + w + gap <= other.x || at >= other.x + other.width + gap)
        if (free(centred))
            return centred
        let best = centred, distance = Infinity
        for (const other of shown)
            for (const at of [other.x + other.width + gap, other.x - w - gap])
                if (free(at) && Math.abs(at - centred) < distance) {
                    best = at
                    distance = Math.abs(at - centred)
                }
        return best
    }
    function valueText(value) {
        if (value === undefined || value === null || isNaN(value))
            return "–"
        // One minus sign everywhere, the typographic one.
        const text = Number.isInteger(value) ? String(value) : String(Number(value.toPrecision(6)))
        return text.startsWith("-") ? "−" + text.substring(1) : text
    }

    // The Plot's own ground, the family's window surface: in a plain
    // ApplicationWindow it draws on the Theme's colour, not the window's.
    Rectangle {
        objectName: "plotGround"
        anchors.fill: parent
        color: Theme.surfaceWindow
        Rectangle {
            visible: plot.headerColor.a > 0
            width: parent.width
            height: headerRow.y + headerRow.height + Type.tight + 1
            color: plot.headerColor
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.outlineVariant
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: Type.spacing

        RowLayout {
            id: headerRow
            Layout.bottomMargin: plot.headerColor.a > 0 ? Type.tight + 1 : 0
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.topMargin: Type.tight
            spacing: Type.groupSpacing
            RowLayout {
                id: leadingSlot
                objectName: "plotLeading"
                visible: children.length > 0 && plot.leadingShown
                Layout.fillWidth: plot.recording
                Layout.minimumWidth: 0
                spacing: Type.spacing
            }
            CheckBox {
                id: follow
                objectName: "plotFollow"
                visible: plot.followable && plot.narrowStep < 3
                text: qsTr("Follow")
                checked: view.following
                focusPolicy: Qt.TabFocus
                onToggled: view.following = checked
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Keep the newest readings in view. Moving or zooming the time stops it; End brings it back.")
                Accessible.name: qsTr("Follow the newest readings")
                Accessible.description: qsTr("Keep the newest readings in view (End). Moving or zooming the time stops following; reading goes on.")
            }
            // Narrow: Follow as its icon, filled while following.
            IconToolButton {
                id: followIcon
                objectName: "plotFollowIcon"
                visible: plot.followable && plot.narrowStep >= 3
                iconName: "follow"
                text: qsTr("Follow the newest reading")
                shortcutText: qsTr("End")
                checkable: true
                checked: view.following
                switchedOn: checked
                toggles: true
                onToggled: view.following = checked
                Accessible.description: qsTr("Keep the newest readings in view (End). Moving or zooming the time stops following; reading goes on.")
            }
            // 10 s | 1 min | 10 min | All, as the Watchlist's List | Tree:
            // the chosen one filled, Left and Right move between them.
            Row {
                id: presets
                objectName: "plotPresets"
                visible: plot.narrowStep < 2
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Time span")
                Layout.preferredHeight: Type.controlHeight
                spacing: 0
                ButtonGroup { id: presetGroup }
                Repeater {
                    id: presetButtons
                    model: plot.spans
                    delegate: Button {
                        required property var modelData
                        required property int index
                        objectName: "plotPreset_" + modelData.seconds
                        width: implicitContentWidth + leftPadding + rightPadding
                        height: Type.controlHeight
                        verticalPadding: 0
                        font.pointSize: Type.caption
                        text: modelData.text
                        checkable: true
                        checked: here.chosen(modelData.seconds)
                        flat: !checked
                        ButtonGroup.group: presetGroup
                        focusPolicy: checked || activeFocus ? Qt.StrongFocus : Qt.ClickFocus
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name
                        Accessible.description: qsTr("Key %1").arg(index + 1)
                        onClicked: {
                            here.chooseSpan(modelData.seconds)
                            checked = Qt.binding(() => here.chosen(modelData.seconds))
                        }
                        Keys.onLeftPressed: {
                            const at = Math.max(0, index - 1)
                            here.chooseSpan(presetButtons.model[at].seconds)
                            presetButtons.itemAt(at).forceActiveFocus(Qt.TabFocusReason)
                        }
                        Keys.onRightPressed: {
                            const at = Math.min(presetButtons.count - 1, index + 1)
                            here.chooseSpan(presetButtons.model[at].seconds)
                            presetButtons.itemAt(at).forceActiveFocus(Qt.TabFocusReason)
                        }
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 700
                        ToolTip.text: qsTr("%1 (%2)").arg(modelData.name).arg(index + 1)
                    }
                }
            }
            // Too narrow for four: one button showing the span, "10 s ▾", as
            // the Watchlist's "Hex ▾"; as wide as its widest word, the four in
            // its menu.
            Button {
                id: spanButton
                objectName: "plotSpanButton"
                visible: plot.narrowStep >= 2
                FontMetrics { id: spanMetrics; font: spanButton.font }
                implicitWidth: {
                    void spanMetrics.font
                    const words = plot.spans.map(span => span.text).concat([plot.spanWords()])
                    return Math.ceil(Math.max(...words.map(word => spanMetrics.advanceWidth(word + " ▾"))))
                           + leftPadding + rightPadding
                }
                Layout.preferredHeight: Type.controlHeight
                verticalPadding: 0
                flat: true
                focusPolicy: Qt.TabFocus
                font.pointSize: Type.caption
                text: plot.spanWords() + " ▾"
                onClicked: spanMenu.popup(spanButton, 0, spanButton.height)
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: qsTr("Time span: %1").arg(plot.spanWords())
                ToolTip.visible: (hovered || visualFocus) && !spanMenu.visible
                ToolTip.delay: 700
                ToolTip.text: qsTr("The time in view; keys 1 to 4 choose it")
                Menu {
                    id: spanMenu
                    objectName: "plotSpanMenu"
                    ButtonGroup { id: spanItems; exclusive: true }
                    Repeater {
                        model: plot.spans
                        MenuItem {
                            required property var modelData
                            required property int index
                            objectName: "plotSpanItem_" + modelData.seconds
                            text: modelData.text + "\t" + (index + 1)
                            checkable: true
                            checked: here.chosen(modelData.seconds)
                            ButtonGroup.group: spanItems
                            Accessible.name: modelData.name
                            onTriggered: here.chooseSpan(modelData.seconds)
                        }
                    }
                }
            }
            // The wheel, + and - zoom as well: the first to give way.
            IconToolButton {
                id: zoomOut
                objectName: "plotZoomOut"
                visible: plot.narrowStep < 1
                iconName: "zoomOut"
                text: qsTr("Zoom out")
                shortcutText: qsTr("Minus")
                onClicked: view.zoom(1.25)
            }
            IconToolButton {
                id: zoomIn
                objectName: "plotZoomIn"
                visible: plot.narrowStep < 1
                iconName: "zoomIn"
                text: qsTr("Zoom in")
                shortcutText: qsTr("Plus")
                onClicked: view.zoom(0.8)
            }
            // Back to the view before the last move by hand: a zoom, a box, a
            // pan, a preset.
            IconToolButton {
                id: back
                objectName: "plotBack"
                iconName: "undo"
                text: qsTr("Go back to the previous view")
                shortcutText: qsTr("Backspace")
                enabled: view.canGoBack
                disabledReason: qsTr("no earlier view")
                onClicked: view.goBack()
            }
            Item { Layout.fillWidth: true }
            // A segment as the spans are: filled while on, the header's height.
            Button {
                id: measureToggle
                objectName: "plotMeasureToggle"
                visible: plot.plotted.length > 0
                Layout.preferredHeight: Type.controlHeight
                verticalPadding: 0
                font.pointSize: Type.caption
                text: qsTr("Measure")
                checkable: true
                checked: plot.measuring
                flat: !checked
                focusPolicy: Qt.TabFocus
                onToggled: plot.measuring = checked
                ToolTip.visible: hovered || visualFocus
                ToolTip.delay: 700
                ToolTip.text: qsTr("Measure every curve over the time in view, or from the reference to the end (M). Shift and a click pin the end.")
            }
            RowLayout {
                id: trailingSlot
                objectName: "plotTrailing"
                // Gives way after Follow's icon, before the axis' words.
                visible: children.length > 0 && !plot.trailingGivesWay
                spacing: Type.spacing
            }
        }

        // The host's own lines.
        ColumnLayout {
            id: belowSlot
            objectName: "plotBelow"
            visible: plot.belowShown
            Layout.fillWidth: true
            Layout.topMargin: plot.headerColor.a > 0 ? -Type.spacing : 0
            spacing: 0
        }
        // What the last drop did, said once, until the next one or ×.
        RowLayout {
            objectName: "plotNotice"
            visible: plot.notice.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.spacing
            Label {
                objectName: "plotNoticeText"
                Layout.fillWidth: true
                text: plot.notice
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.textSecondary
                font.pointSize: Type.caption
                Accessible.role: Accessible.AlertMessage
                Accessible.name: plot.notice
            }
            ToolButton {
                objectName: "plotNoticeClose"
                Layout.preferredWidth: Type.chipHeight
                Layout.preferredHeight: Type.chipHeight
                padding: 0
                flat: true
                focusPolicy: Qt.TabFocus
                text: qsTr("×")
                Accessible.name: qsTr("Dismiss")
                onClicked: plot.notice = ""
            }
        }
        // A recording's readings on their way into a file, and the way out.
        RowLayout {
            objectName: "plotSaving"
            visible: here.savingShown
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.spacing
            Label {
                objectName: "plotSavingText"
                Layout.fillWidth: true
                text: !here.savingShown || !here.saver ? ""
                    : qsTr("Saving %1… %2 %").arg(here.nameOf(here.saver.file)).arg(Math.floor(100 * Math.max(0, here.saver.saving)))
                      + (here.saver.secondsLeft >= 0 ? qsTr(", about %L1 s left").arg(Math.ceil(here.saver.secondsLeft)) : "")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.textSecondary
                font.pointSize: Type.caption
            }
            ToolButton {
                objectName: "plotSavingCancel"
                text: qsTr("Cancel")
                flat: true
                focusPolicy: Qt.TabFocus
                onClicked: {
                    here.cancelled = true
                    here.saver.cancel()
                }
            }
        }
        // What Copy picture takes: the table or the chips, and the graph.
        ColumnLayout {
            id: plotPicture
            objectName: "plotPicture"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Type.spacing

            // The measurements: what range, then a row per curve.
            ColumnLayout {
                id: measureTable
                objectName: "plotMeasure"
                visible: plot.measuring && plot.plotted.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: Type.padding
                Layout.rightMargin: Type.padding
                spacing: 0
                readonly property var range: {
                    plot.shownTick
                    view.cursorShown
                    view.referenceShown
                    view.endShown
                    return measureTable.visible ? view.measureRange() : ({})
                }
                readonly property real cell: Math.max(valueCell.advanceWidth, headerCell.advanceWidth) + Type.spacing
                // The Name column keeps nine characters of the body at the least:
                // all seven figures when they fit beside it, else five, else three.
                readonly property real nameWidth: Type.bodyPixels * 9
                // The scroll bar's room while the rows scroll.
                readonly property real barRoom: measureRows.scrolls ? measureBar.width : 0
                // The Unit column (VL-3f): only while a plotted number declares
                // a unit, as wide as the widest (five body widths at most). It
                // never gives way; the figures drop first.
                readonly property var units: {
                    plot.traces ? plot.traces.appearanceRevision : 0
                    const out = []
                    for (const path of plot.plotted) {
                        const unit = plot.traces && typeof plot.traces.unit === "function" && !plot.traces.categorical(path)
                                     ? plot.traces.unit(path) : ""
                        if (unit.length > 0)
                            out.push(unit)
                    }
                    return out
                }
                readonly property real unitWidth: {
                    if (units.length === 0)
                        return 0
                    let widest = 0
                    for (const unit of units)
                        widest = Math.max(widest, unitMetrics.advanceWidth(unit))
                    widest = Math.max(widest, unitMetrics.advanceWidth(qsTr("Unit")))
                    return Math.min(Math.ceil(widest) + Type.spacing, Type.bodyPixels * 5)
                }
                readonly property int columns: {
                    const room = width - 2 * Type.chipHeight - Type.spacing - barRoom - nameWidth - unitWidth
                    return room >= 7 * cell ? 7 : room >= 5 * cell ? 5 : 3
                }
                FontMetrics { id: unitMetrics; font.pointSize: Type.caption }
                // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
                // The curve's swatch and name keep the left end and its × the
                // right; the unit and the figures between move, size and hide.
                ColumnArrangement {
                    id: measureColumns
                    objectName: "plotMeasureColumnLayout"
                    key: "plot.measure"
                    columns: [
                        {id: "swatch", title: "", kind: "glyph", anchor: "start"},
                        {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
                        {id: "unit", title: qsTr("Unit"), kind: "text", optional: true},
                        {id: "now", title: qsTr("Reading"), kind: "number", optional: true},
                        {id: "delta", title: "Δ", kind: "number", optional: true},
                        {id: "min", title: qsTr("Min"), kind: "number", optional: true},
                        {id: "max", title: qsTr("Max"), kind: "number", optional: true},
                        {id: "mean", title: qsTr("Mean"), kind: "number", optional: true},
                        {id: "pkpk", title: qsTr("Pk-pk"), kind: "number", optional: true},
                        {id: "std", title: qsTr("Std dev"), kind: "number", optional: true},
                        {id: "remove", title: "", kind: "action", anchor: "end"}
                    ]
                }
                readonly property var figures: ["now", "delta", "min", "max", "mean", "pkpk", "std"]
                // The figures the room shows, as the table chose them before CO-1.
                readonly property var roomKeys: columns === 7 ? ["now", "delta", "min", "max", "mean", "pkpk", "std"]
                                              : columns === 5 ? ["now", "delta", "min", "max", "mean"] : ["now", "min", "max"]
                // The figures shown, in the user's order: by the room unless the
                // user showed or hid one. A row's tooltip gives the others.
                readonly property var keys: {
                    void measureColumns.revision
                    return measureColumns.order.filter(function(id) {
                        return measureTable.figures.indexOf(id) >= 0
                               && measureColumns.shownWhen(id, measureTable.roomKeys.indexOf(id) >= 0)
                    })
                }
                readonly property bool unitShown: { void measureColumns.revision; return measureColumns.shownWhen("unit", unitWidth > 0) }
                readonly property real unitColumn: unitShown ? Math.max(unitWidth, Math.ceil(unitMetrics.advanceWidth(qsTr("Unit"))) + Type.spacing) : 0
                // The widths the user gave, in pixels at this zoom; a column never
                // takes more than 60 % of the table.
                readonly property var userWidths: {
                    void measureColumns.revision
                    const out = {}
                    for (const id of ["name", "unit"].concat(figures)) {
                        const ems = measureColumns.widthEms(id)
                        if (ems > 0)
                            out[id] = id === "name" ? ems * Type.bodyPixels : Math.min(ems * Type.bodyPixels, width * 0.6)
                    }
                    return out
                }
                // A figure never narrower than the widest number it writes.
                readonly property real numberLeast: Math.ceil(valueCell.advanceWidth) + Type.spacing
                readonly property real unitLeast: Math.ceil(unitMetrics.advanceWidth(qsTr("Unit"))) + Type.spacing
                function figureWidth(key) { return userWidths[key] > 0 ? Math.max(numberLeast, userWidths[key]) : cell }
                function middleWidth(id) {
                    return id === "unit" ? (userWidths.unit > 0 && unitShown ? Math.max(unitLeast, userWidths.unit) : unitColumn)
                                         : figureWidth(id)
                }
                // The columns between the name and the ×, in the user's order.
                readonly property var middleOrder: {
                    void measureColumns.revision
                    return measureColumns.order.filter(function(id) {
                        return (id === "unit" && measureTable.unitShown) || measureTable.keys.indexOf(id) >= 0
                    })
                }
                // Where everything stands in a row (and in the titles), from the
                // table's left edge: the swatch, the name - what the others leave,
                // or less when the user narrowed it - the columns between, and the ×
                // at the right, the room a narrowed name leaves before it.
                readonly property real rowWidth: width - barRoom
                readonly property real removeX: rowWidth - Type.chipHeight
                readonly property real middleTotal: middleOrder.reduce(function(sum, id) { return sum + measureTable.middleWidth(id) }, 0)
                readonly property real nameRoom: Math.max(0, removeX - Type.spacing - middleTotal - Type.chipHeight)
                readonly property real nameColumn: userWidths.name > 0 ? Math.min(nameRoom, Math.max(Type.nameFloor, userWidths.name)) : nameRoom
                readonly property var columnX: {
                    const out = {}
                    let x = Type.chipHeight + nameColumn
                    for (const id of middleOrder) {
                        out[id] = x
                        x += middleWidth(id)
                    }
                    return out
                }
                // A state's shares: over the widest run of shown figures that holds
                // neither its reading nor Δ - every figure after them, as the table
                // opens.
                readonly property var sharesSpan: {
                    let best = {x: 0, width: 0}, run = null
                    for (const id of middleOrder) {
                        if (keys.indexOf(id) < 0 || id === "now" || id === "delta") {
                            run = null
                            continue
                        }
                        if (!run)
                            run = {x: columnX[id], width: 0}
                        run.width += figureWidth(id)
                        if (run.width > best.width)
                            best = {x: run.x, width: run.width}
                    }
                    return best
                }
                // The header's columns as laid out now, left to right.
                readonly property var columnCells: {
                    const out = [{id: "name", x: Type.chipHeight, width: nameColumn, title: qsTr("Name"), movable: false,
                                  resizable: true, flex: !userWidths.name, min: Type.nameFloor}]
                    for (const id of middleOrder)
                        out.push({id: id, x: columnX[id], width: middleWidth(id), title: id === "unit" ? qsTr("Unit") : title(id),
                                  movable: true, resizable: true, min: id === "unit" ? unitLeast : numberLeast,
                                  max: width * 0.6})
                    return out
                }
                // A column's title. The first says whose reading it is: the
                // cursor's while the cursor is in view, else the end's while one is
                // pinned, else the newest.
                function title(key) {
                    switch (key) {
                    case "now":
                        return plot.cursorInView ? qsTr("At cursor") : view.endShown ? qsTr("At end") : qsTr("Newest")
                    case "delta":
                        return "Δ"
                    case "min":
                        return qsTr("Min")
                    case "max":
                        return qsTr("Max")
                    case "mean":
                        return qsTr("Mean")
                    case "pkpk":
                        return qsTr("Pk-pk")
                    default:
                        return qsTr("Std dev")
                    }
                }
                TextMetrics { id: valueCell; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "−0.000000" }
                TextMetrics { id: headerCell; font.pointSize: Type.caption; text: qsTr("At cursor") }
                Label {
                    objectName: "plotMeasureRange"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.pointSize: Type.caption
                    text: !measureTable.range.toUtcMs ? ""
                        : (measureTable.range.pinned ? qsTr("Reference to end") : qsTr("In view")) + " · "
                          + plot.clockText(measureTable.range.fromUtcMs) + " – " + plot.clockText(measureTable.range.toUtcMs) + " · "
                          + plot.spanText(measureTable.range.seconds * 1000) + " · "
                          + (measureTable.range.recorded ? qsTr("%L1 rows of %2 readings").arg(measureTable.range.readings).arg(measureTable.range.recorded)
                             : measureTable.range.held ? qsTr("%L1 rows, not every reading").arg(measureTable.range.readings)
                                                     : qsTr("%L1 readings").arg(measureTable.range.readings))
                          + (measureTable.range.failed > 0 ? " · " + (measureTable.range.failed === 1 ? qsTr("1 failed read")
                                                                                         : qsTr("%L1 failed reads").arg(measureTable.range.failed)) : "")
                }
                // A long recorded view: which figures are not of every reading. The lowest
                // and the highest are.
                Label {
                    objectName: "plotMeasureHeld"
                    Layout.fillWidth: true
                    visible: !!measureTable.range.heldNumbers && (measureTable.keys.indexOf("mean") >= 0 || measureTable.keys.indexOf("std") >= 0)
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: Theme.warning
                    font.pointSize: Type.caption
                    text: visible ? qsTr("Mean and Std dev marked ≈ come from %1, not from every reading. Zoom in for the exact ones.")
                                      .arg(measureTable.range.heldNumbers) : ""
                }
                // The reference is older than the readings kept.
                Label {
                    objectName: "plotMeasureTrimmed"
                    Layout.fillWidth: true
                    visible: measureTable.range.keptFromUtcMs !== undefined
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: Theme.warning
                    font.pointSize: Type.caption
                    text: visible ? qsTr("Readings before %1 are no longer kept; measured from there.")
                                      .arg(plot.clockText(measureTable.range.keptFromUtcMs)) : ""
                }
                // The column titles where the rows' cells stand, and over them the
                // gestures that arrange the columns.
                Item {
                    objectName: "plotMeasureTitles"
                    z: 1 // the resize guide lies over the rows
                    Layout.fillWidth: true
                    Layout.preferredHeight: nameTitle.implicitHeight
                    Text {
                        id: nameTitle
                        x: Type.chipHeight
                        width: measureTable.nameColumn
                        elide: Text.ElideRight
                        text: qsTr("Name")
                        color: Theme.textSecondary
                        font.pointSize: Type.caption
                    }
                    Text {
                        objectName: "plotMeasureUnitTitle"
                        visible: measureTable.unitShown
                        x: measureTable.columnX.unit || 0
                        width: measureTable.middleWidth("unit")
                        elide: Text.ElideRight
                        text: qsTr("Unit")
                        color: Theme.textSecondary
                        font.pointSize: Type.caption
                    }
                    Repeater {
                        model: measureTable.keys
                        delegate: Text {
                            required property string modelData
                            objectName: "plotMeasureTitle_" + modelData
                            x: measureTable.columnX[modelData] || 0
                            width: measureTable.figureWidth(modelData)
                            horizontalAlignment: Text.AlignRight
                            text: measureTable.title(modelData)
                            color: Theme.textSecondary
                            font.pointSize: Type.caption
                            readonly property string tip: {
                                switch (modelData) {
                                case "mean":
                                    return measureTable.range.heldNumbers ? qsTr("Mean of %1").arg(measureTable.range.heldNumbers)
                                                                          : qsTr("Mean of the %L1 readings").arg(measureTable.range.readings)
                                case "pkpk":
                                    return qsTr("Peak to peak: Max − Min")
                                case "std":
                                    return qsTr("Spread about the mean: the AC RMS of the readings")
                                case "delta":
                                    return qsTr("Change from the reference")
                                default:
                                    return ""
                                }
                            }
                            HoverHandler { id: titleHover }
                            PlainToolTip {
                                objectName: "plotMeasureTitleTip"
                                visible: titleHover.hovered && parent.tip.length > 0
                                delay: 500
                                text: parent.tip
                            }
                        }
                    }
                    // Drag a gap to size a column, a title to move it, right-click
                    // for the columns and Reset; one Tab stop.
                    ColumnHeader {
                        objectName: "plotMeasureColumnHeader"
                        anchors.fill: parent
                        layout: measureColumns
                        cells: measureTable.columnCells
                        gap: 0
                        spare: {
                            const last = measureTable.columnCells[measureTable.columnCells.length - 1]
                            return Math.max(0, measureTable.removeX - Type.spacing - last.x - last.width)
                        }
                        guideHeight: measureRows.height
                        automatic: ({unit: measureTable.unitWidth > 0, now: measureTable.roomKeys.indexOf("now") >= 0,
                                     delta: measureTable.roomKeys.indexOf("delta") >= 0, min: true, max: true,
                                     mean: measureTable.roomKeys.indexOf("mean") >= 0,
                                     pkpk: measureTable.roomKeys.indexOf("pkpk") >= 0,
                                     std: measureTable.roomKeys.indexOf("std") >= 0})
                        onLeave: measureRows.forceActiveFocus()
                    }
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outlineVariant }
                // A row per curve: three at the least, else up to 40 % of the
                // Plot's height, then they scroll.
                ListView {
                    id: measureRows
                    objectName: "plotMeasureRows"
                    Layout.fillWidth: true
                    Layout.preferredHeight: count * Type.rowHeight
                    Layout.maximumHeight: Math.max(3 * Type.rowHeight, plot.height * 0.4)
                    readonly property bool scrolls: contentHeight > height + 0.5
                    clip: true
                    interactive: scrolls
                    boundsBehavior: Flickable.StopAtBounds
                    model: plot.plotted
                    ScrollBar.vertical: ScrollBar {
                        id: measureBar
                        objectName: "plotMeasureScrollBar"
                        policy: ScrollBar.AsNeeded
                    }
                    delegate: Rectangle {
                        id: measureRow
                        activeFocusOnTab: true
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.focusRing
                        // The chip menu from the keyboard: Go to minimum / maximum.
                        Keys.onPressed: (event) => {
                            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                                chipMenu.openAt(measureRow.path, measureRow, Type.chipHeight, measureRow.height)
                                event.accepted = true
                            }
                        }
                        required property string modelData
                        required property int index
                        objectName: "plotMeasureRow"
                        readonly property string path: modelData
                        readonly property bool states: plot.traces ? plot.traces.categorical(path) : false
                        readonly property var stats: {
                            plot.shownTick
                            measureTable.range
                            return measureTable.visible ? view.statistics(path) : ({})
                        }
                        // The reading at the cursor while it is in view, else at the
                        // end while one is pinned, else the newest.
                        readonly property var current: {
                            plot.shownTick
                            view.cursorUtcMs
                            view.endUtcMs
                            view.rightUtcMs
                            if (!plot.traces)
                                return undefined
                            return plot.cursorInView ? view.valueAt(path)
                                 : view.endShown ? view.endValue(path)
                                 : plot.recording ? view.valueAtRight(path) : plot.traces.latest(path)
                        }
                        readonly property var reference: {
                            view.referenceShown
                            view.referenceUtcMs
                            return view.referenceValue(path)
                        }
                        readonly property string drawnAs: {
                            plot.traces ? plot.traces.appearanceRevision : 0
                            return plot.traces ? plot.transformText(plot.traces.multiplier(path), plot.traces.offset(path)) : ""
                        }
                        // Mean and Std dev to one decimal more than Min and Max
                        // give; -1 when those are not plain decimals.
                        readonly property int decimals: {
                            const low = plot.decimalsOf(number(stats.min)), high = plot.decimalsOf(number(stats.max))
                            return low < 0 || high < 0 ? -1 : Math.max(low, high) + 1
                        }
                        // Every figure's text. A state gives its reading in words
                        // and no difference.
                        readonly property string unit: {
                            plot.traces ? plot.traces.appearanceRevision : 0
                            return plot.traces && typeof plot.traces.unit === "function" && !states ? plot.traces.unit(path) : ""
                        }
                        // Bare numbers, so the digits align; the unit has its column.
                        readonly property var cells: ({
                            now: states ? (current === undefined ? "–" : plot.traces.stateText(path, current)) : number(current),
                            delta: states || reference === undefined || current === undefined ? ""
                                 : texts.delta(current - reference, path),
                            min: number(stats.min),
                            max: number(stats.max),
                            mean: spread(stats.mean),
                            pkpk: texts.apart(stats.peakToPeak, path),
                            std: spread(stats.deviation)
                        })
                        // What a narrow table leaves out, for the row's tooltip:
                        // "Δ +2.4 · Mean 4.95 · Pk-pk 2.3 · Std dev 0.69".
                        readonly property string hidden: {
                            if (states)
                                return ""
                            const names = {delta: "Δ", min: qsTr("Min"), max: qsTr("Max"), mean: qsTr("Mean"),
                                           pkpk: qsTr("Pk-pk"), std: qsTr("Std dev")}
                            const parts = []
                            for (const key of ["delta", "min", "max", "mean", "pkpk", "std"])
                                if (measureTable.keys.indexOf(key) < 0 && cells[key].length > 0 && cells[key] !== "–")
                                    parts.push(names[key] + " " + cells[key])
                            return parts.join(" · ")
                        }
                        // What bounds the value (VL-3), as the chip says it.
                        readonly property string bounds: {
                            plot.traces ? plot.traces.appearanceRevision : 0
                            return plot.traces && typeof plot.traces.boundsWords === "function" ? plot.traces.boundsWords(path) : ""
                        }
                        // Min or Max under the pointer: their tooltip, not the row's.
                        property int extremeHovers: 0
                        function number(value) { return texts.reading(value, path) }
                        // All of the readings that are drawn with fewer digits, for the row's tooltip.
                        readonly property string whole: [[qsTr("Now"), current], [qsTr("Min"), stats.min], [qsTr("Max"), stats.max]]
                            .map(each => [each[0], states ? "" : texts.whole(each[1], path)])
                            .filter(each => each[1].length > 0).map(each => each[0] + " " + each[1]).join(" · ")
                        function spread(value) {
                            const text = decimals < 0 ? number(value) : plot.fixedText(value, decimals)
                            return stats.thinned ? "≈" + text : text
                        }
                        width: measureRows.width - measureTable.barRoom
                        height: Type.rowHeight
                        color: index % 2 ? Theme.surfaceAlternate : "transparent"
                        // The cells where the table's columns stand (columnX).
                        Item {
                            anchors.fill: parent
                            Item {
                                width: Type.chipHeight
                                height: parent.height
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: Type.iconSize
                                    height: 2
                                    color: { plot.traces ? plot.traces.appearanceRevision : 0; return view.curveColor(measureRow.path) }
                                }
                                TapHandler { onTapped: curveSettings.openFor(measureRow.path) }
                            }
                            // Its name, then how it is drawn when not as read: the
                            // table gives readings while the line is drawn scaled.
                            RowLayout {
                                x: Type.chipHeight
                                width: measureTable.nameColumn
                                height: parent.height
                                spacing: Type.tight
                                Text {
                                    objectName: "plotMeasureName"
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: implicitWidth
                                    text: measureRow.path
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    color: Theme.textPrimary
                                    font.pointSize: Type.caption
                                    TapHandler { onTapped: view.focusedPath = view.focusedPath === measureRow.path ? "" : measureRow.path }
                                }
                                Rectangle {
                                    objectName: "plotMeasureTransform"
                                    visible: measureRow.drawnAs.length > 0
                                    Layout.preferredWidth: measureTag.implicitWidth + 2 * Type.tight
                                    Layout.preferredHeight: Type.chipHeight - 2
                                    radius: Type.radius
                                    color: "transparent"
                                    border.color: Theme.warning
                                    Text {
                                        id: measureTag
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        font.family: Type.fixedFamily
                                        font.pointSize: Type.caption
                                        color: Theme.warning
                                        text: measureRow.drawnAs
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }
                            Text {
                                objectName: "plotMeasureUnit"
                                visible: measureTable.unitShown
                                x: measureTable.columnX.unit || 0
                                width: measureTable.middleWidth("unit")
                                anchors.verticalCenter: parent.verticalCenter
                                text: measureRow.unit
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: Theme.textSecondary
                                font.pointSize: Type.caption
                            }
                            Repeater {
                                model: measureTable.keys
                                delegate: Text {
                                    id: statCell
                                    required property string modelData
                                    // Min's and Max's reading time: a click puts the
                                    // cursor there.
                                    readonly property var at: modelData === "min" ? measureRow.stats.minUtcMs
                                                            : modelData === "max" ? measureRow.stats.maxUtcMs : undefined
                                    objectName: "plotMeasure_" + modelData
                                    // A state shows its reading and an empty Δ; its
                                    // shares span the rest.
                                    visible: !measureRow.states || modelData === "now" || modelData === "delta"
                                    x: measureTable.columnX[modelData] || 0
                                    width: measureTable.figureWidth(modelData)
                                    anchors.verticalCenter: parent.verticalCenter
                                    horizontalAlignment: Text.AlignRight
                                    text: measureRow.cells[modelData]
                                    textFormat: Text.PlainText
                                    elide: measureRow.states ? Text.ElideRight : Text.ElideNone
                                    font.family: Type.fixedFamily
                                    font.pointSize: Type.caption
                                    font.underline: at !== undefined && extremeHover.hovered
                                    color: at !== undefined && extremeHover.hovered ? Theme.accent : Theme.textPrimary
                                    // Whether this cell is in the row's count: a cell made
                                    // anew under the pointer (a column hidden, the table
                                    // narrowed) takes its count with it.
                                    property bool counted: false
                                    Component.onDestruction: if (counted) --measureRow.extremeHovers
                                    HoverHandler {
                                        id: extremeHover
                                        enabled: statCell.at !== undefined
                                        cursorShape: Qt.PointingHandCursor
                                        onHoveredChanged: {
                                            if (hovered === statCell.counted)
                                                return
                                            statCell.counted = hovered
                                            measureRow.extremeHovers += hovered ? 1 : -1
                                        }
                                    }
                                    TapHandler {
                                        enabled: statCell.at !== undefined
                                        onTapped: view.putCursorAt(statCell.at)
                                    }
                                    PlainToolTip {
                                        visible: extremeHover.hovered
                                        delay: 700
                                        text: statCell.at === undefined ? ""
                                            : qsTr("Put the cursor on this reading, %1").arg(plot.clockText(statCell.at))
                                    }
                                }
                            }
                            // A state: its share of the time and its changes, over
                            // the figures after its reading.
                            Text {
                                objectName: "plotMeasureShares"
                                visible: measureRow.states && measureTable.sharesSpan.width > 0
                                x: measureTable.sharesSpan.x
                                width: measureTable.sharesSpan.width
                                anchors.verticalCenter: parent.verticalCenter
                                // Apart from the state's word when no Δ is between.
                                leftPadding: Type.spacing
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                                text: plot.sharesText(measureRow.stats)
                                color: Theme.textPrimary
                                font.pointSize: Type.caption
                            }
                            ToolButton {
                                objectName: "plotMeasureRemove"
                                visible: !plot.curvesFixed
                                x: measureTable.removeX
                                width: Type.chipHeight
                                height: Type.rowHeight
                                padding: 0
                                flat: true
                                focusPolicy: Qt.TabFocus
                                text: qsTr("×")
                                Accessible.name: here.byDays ? qsTr("Take %1 off the graph").arg(measureRow.path)
                                               : plot.recording ? qsTr("Remove %1 from the Trend").arg(measureRow.path)
                                                                : qsTr("Remove %1 from the Plot").arg(measureRow.path)
                                onClicked: plot.traces.unplot(measureRow.path)
                            }
                        }
                        HoverHandler { id: rowHover }
                        PlainToolTip {
                            objectName: "plotMeasureRowTip"
                            visible: rowHover.hovered && text.length > 0 && measureRow.extremeHovers === 0
                            delay: 700
                            // What a narrow table leaves out, and where that comes from when not
                            // from every reading, then what bounds the value.
                            text: [measureRow.whole, measureRow.hidden,
                                   measureRow.hidden.indexOf("≈") >= 0 ? qsTr("≈ comes from %1").arg(measureTable.range.heldNumbers) : "",
                                   measureRow.bounds].filter(part => part.length > 0).join("\n")
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: chipMenu.openFor(measureRow.path)
                        }
                        Accessible.role: Accessible.Row
                        Accessible.name: measureRow.states ? qsTr("%1, %2").arg(measureRow.path).arg(plot.sharesText(measureRow.stats))
                            : qsTr("%1: minimum %2, maximum %3, mean %4, peak to peak %5, standard deviation %6")
                                .arg(measureRow.unit.length > 0 ? qsTr("%1, in %2").arg(measureRow.path).arg(measureRow.unit) : measureRow.path)
                                .arg(measureRow.cells.min).arg(measureRow.cells.max)
                                .arg(measureRow.cells.mean.replace("≈", qsTr("about") + " "))
                                .arg(measureRow.cells.pkpk)
                                .arg(measureRow.cells.std.replace("≈", qsTr("about") + " "))
                    }
                }
            }
            // A chip per plotted value: its colour, its path, its newest reading,
            // and × to take it off the Plot (its readings are kept). Up to three
            // rows of them, then they scroll, so the graph keeps its room.
            Flickable {
                id: legendScroll
                objectName: "plotLegendScroll"
                visible: (plot.plotted.length > 0 || plot.adds) && !plot.measuring
                Layout.fillWidth: true
                Layout.leftMargin: Type.padding
                Layout.rightMargin: Type.padding
                Layout.preferredHeight: Math.min(legend.implicitHeight, (plot.oneChipRow ? Type.controlHeight
                                                                                         : 3 * Type.controlHeight + 2 * Type.spacing)
                                                                        + (addChip.open ? addChip.implicitHeight + Type.spacing : 0))
                readonly property bool scrolls: legend.implicitHeight > height + 0.5
                contentWidth: width
                contentHeight: legend.implicitHeight
                clip: true
                interactive: scrolls
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    id: legendBar
                    objectName: "plotLegendScrollBar"
                    policy: ScrollBar.AsNeeded
                }
                Flow {
                    id: legend
                    objectName: "plotLegend"
                    width: legendScroll.width - (legendScroll.scrolls ? legendBar.width : 0)
                    spacing: Type.spacing
                    Repeater {
                        model: plot.plotted
                        delegate: Rectangle {
                            id: chip
                            required property string modelData
                            required property int index
                            objectName: "plotChip"
                            // A drop's new curves come in as one block (DD-1); the
                            // legend's flow places them, so only their opacity moves.
                            Component.onCompleted: if (!plot.reducedMotion && index >= plot.settleFrom && Date.now() < plot.settleUntil)
                                chipSettle.start()
                            OpacityAnimator { id: chipSettle; target: chip; from: 0; to: 1; duration: Motion.settle; easing.type: Easing.OutCubic }
                            readonly property string path: modelData
                            // By days a number is of the cursor's time, or of now: the last one of a run
                            // that is over would be taken for now's.
                            readonly property bool speaks: !here.byDays || plot.cursorInView || (plot.writing && view.following)
                            readonly property color curve: {
                                plot.traces ? plot.traces.appearanceRevision : 0
                                return view.curveColor(path)
                            }
                            readonly property string drawnAs: {
                                plot.traces ? plot.traces.appearanceRevision : 0
                                return plot.traces ? plot.transformText(plot.traces.multiplier(path), plot.traces.offset(path)) : ""
                            }
                            // Its newest reading; its reading at the cursor while the
                            // cursor is shown.
                            readonly property var current: {
                                plot.shownTick
                                view.cursorUtcMs
                                view.rightUtcMs
                                if (!plot.traces || !speaks)
                                    return undefined
                                return plot.cursorInView ? view.valueAt(path)
                                     : plot.recording ? view.valueAtRight(path) : plot.traces.latest(path)
                            }
                            // Taken out of the Watchlist: its readings stay, none come.
                            readonly property bool gone: {
                                plot.shownTick
                                // A recorded run's values are all there is: never "not read".
                                return !plot.recording && plot.traces !== null && !plot.traces.watched(path)
                            }
                            readonly property string goneText: {
                                if (!gone || plot.cursorInView)
                                    return ""
                                const at = plot.traces.lastReadUtcMs(path)
                                return isNaN(at) ? qsTr("not read") : qsTr("not read since %1").arg(Qt.formatTime(new Date(at), "HH:mm:ss"))
                            }
                            // A bool or an enum in words ("true", "Idle"), a number as one,
                            // with the unit its device declares (VL-1) in the text's ink.
                            readonly property string words: plot.traces && current !== undefined ? plot.traces.stateText(path, current) : ""
                            // Followed when the unit comes after the chip (appearanceRevision).
                            readonly property string unit: {
                                plot.traces ? plot.traces.appearanceRevision : 0
                                return plot.traces && typeof plot.traces.unit === "function" ? plot.traces.unit(path) : ""
                            }
                            readonly property string shown: words.length > 0 ? words
                                : unit.length > 0 && current !== undefined ? texts.reading(current, path) + " " + unit
                                : texts.reading(current, path)
                            // The number alone, beside the unit in its own ink (VL-3f).
                            readonly property string number: words.length > 0 ? words : texts.reading(current, path)
                            // All of it where it is drawn with fewer digits, for its tooltip.
                            readonly property string whole: words.length > 0 || goneText.length > 0 ? "" : texts.whole(current, path)
                            readonly property bool unitShown: unit.length > 0 && words.length === 0 && current !== undefined
                                                             && goneText.length === 0
                            // A reading past its device's range: the warning ink, the
                            // glyph and the words, never colour alone.
                            readonly property string beyond: {
                                plot.traces ? plot.traces.appearanceRevision : 0
                                return plot.traces && typeof plot.traces.beyondWords === "function" && current !== undefined
                                       && goneText.length === 0 ? plot.traces.beyondWords(path, current) : ""
                            }
                            // What bounds the value, for the tooltip: the lines on the
                            // graph are out of view until the values reach them.
                            readonly property string bounds: {
                                plot.traces ? plot.traces.appearanceRevision : 0
                                return plot.traces && typeof plot.traces.boundsWords === "function" ? plot.traces.boundsWords(path) : ""
                            }
                            // Its difference from the reference, once one is pinned.
                            readonly property string delta: {
                                // A state has no difference: a number does.
                                if (!view.referenceShown || words.length > 0 || (plot.traces && plot.traces.categorical(path)))
                                    return ""
                                const reference = view.referenceValue(path)
                                return reference === undefined || current === undefined ? "Δ –"
                                    : "Δ " + texts.delta(current - reference, path) + (unit.length > 0 ? " " + unit : "")
                            }
                            readonly property bool focused: view.focusedPath === path
                            implicitWidth: chipRow.implicitWidth + 2 * Type.padding
                            implicitHeight: Type.controlHeight
                            radius: Type.radius
                            color: focused ? Theme.stateSelectedInactive : Theme.surface
                            border.color: Theme.outlineVariant
                            RowLayout {
                                id: chipRow
                                anchors.fill: parent
                                anchors.leftMargin: Type.padding
                                anchors.rightMargin: plot.curvesFixed ? Type.padding : Type.tight
                                spacing: Type.spacing
                                ToolButton {
                                    id: curveMark
                                    objectName: "plotChipSettings"
                                    Layout.preferredWidth: Type.chipHeight
                                    Layout.preferredHeight: Type.chipHeight
                                    padding: 0
                                    flat: true
                                    focusPolicy: Qt.TabFocus
                                    Accessible.name: qsTr("Curve settings for %1").arg(chip.path)
                                    ToolTip.text: qsTr("Curve settings: color, multiplier and offset")
                                    ToolTip.visible: hovered || visualFocus
                                    ToolTip.delay: 700
                                    onClicked: curveSettings.openFor(chip.path)
                                    // The chip's menu from the keyboard.
                                    Keys.onPressed: (event) => {
                                        if (event.key === Qt.Key_Delete && !plot.curvesFixed) {
                                            plot.traces.unplot(chip.path)
                                            event.accepted = true
                                        } else if (event.key === Qt.Key_C && event.modifiers === (Qt.AltModifier | Qt.ShiftModifier)) {
                                            Clipboard.setText(chip.path)
                                            event.accepted = true
                                        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                                            chipMenu.openAt(chip.path, curveMark, 0, curveMark.height)
                                            event.accepted = true
                                        }
                                    }
                                    contentItem: Item {
                                        implicitWidth: Type.iconSize
                                        implicitHeight: Type.iconSize
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: parent.width
                                            height: 2
                                            color: chip.curve
                                        }
                                    }
                                }
                                // The path as every panel shows it (NT-1): when room is
                                // short whole segments drop and the nearest parent stays,
                                // so phaseA/H3 and phaseB/H3 still read apart. Text inks
                                // only: the swatch before it carries the curve's colour.
                                PathLabel {
                                    id: chipName
                                    objectName: "plotChipName"
                                    Layout.maximumWidth: Type.bodyPixels * 18
                                    Layout.fillHeight: true
                                    font.pointSize: Type.body
                                    path: plot.briefChips && here.leavesDiffer ? here.leafOf(chip.path) : chip.path
                                    prefixObjectName: "plotChipNamePrefix"
                                    leafObjectName: "plotChipNameLeaf"
                                    // The chip's own tooltip says the whole path and the click.
                                    toolTipEnabled: false
                                    HoverHandler { id: nameHover }
                                    // A click focuses the curve: the values fit it.
                                    TapHandler {
                                        onTapped: view.focusedPath = chip.focused ? "" : chip.path
                                    }
                                    PlainToolTip {
                                        visible: nameHover.hovered
                                        text: (chip.focused ? qsTr("%1. Click to fit the values to every curve again.").arg(chip.path)
                                                            : qsTr("%1. Click to fit the values to this curve.").arg(chip.path))
                                              + (chip.bounds.length > 0 ? "\n" + chip.bounds : "")
                                        delay: 700
                                    }
                                }
                                // Drawn as other than read: says how, in the warning
                                // colour, so the line is never read as the value.
                                Rectangle {
                                    objectName: "plotChipTransform"
                                    visible: chip.drawnAs.length > 0
                                    Layout.preferredWidth: transformText.implicitWidth + 2 * Type.tight
                                    Layout.preferredHeight: Type.chipHeight - 2
                                    radius: Type.radius
                                    color: "transparent"
                                    border.color: Theme.warning
                                    Text {
                                        id: transformText
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        font.family: Type.fixedFamily
                                        font.pointSize: Type.caption
                                        color: Theme.warning
                                        text: chip.drawnAs
                                    }
                                }
                                ErrorGlyph {
                                    objectName: "plotChipBeyond"
                                    visible: chip.beyond.length > 0
                                    color: Theme.warning
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Text {
                                    objectName: "plotChipValue"
                                    visible: chip.speaks
                                    Layout.minimumWidth: plot.briefChips ? 0 : valueWidth.advanceWidth
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    color: chip.goneText.length > 0 ? Theme.textMuted
                                         : chip.beyond.length > 0 ? Theme.warning : Theme.textPrimary
                                    font.family: Type.fixedFamily
                                    font.pointSize: Type.body
                                    text: chip.goneText.length > 0 ? chip.goneText : chip.number
                                    HoverHandler { id: valueHover }
                                    PlainToolTip {
                                        objectName: "plotChipValueTip"
                                        visible: valueHover.hovered && text.length > 0
                                        delay: 500
                                        text: [chip.whole.length > 0 && chip.unit.length > 0 ? chip.whole + " " + chip.unit : chip.whole, chip.beyond]
                                            .filter(part => part.length > 0).join("\n")
                                    }
                                    TextMetrics {
                                        id: valueWidth
                                        font.family: Type.fixedFamily
                                        font.pointSize: Type.body
                                        text: "-0.000000"
                                    }
                                }
                                // The unit, in the secondary ink after the number.
                                Text {
                                    objectName: "plotChipUnit"
                                    visible: chip.unitShown
                                    textFormat: Text.PlainText
                                    color: Theme.textSecondary
                                    font.pointSize: Type.body
                                    text: chip.unit
                                }
                                Text {
                                    objectName: "plotChipDelta"
                                    visible: chip.delta.length > 0
                                    // As wide as a long difference from the moment a
                                    // reference is pinned, so the legend never re-wraps.
                                    Layout.minimumWidth: deltaWidth.advanceWidth
                                    TextMetrics {
                                        id: deltaWidth
                                        font.family: Type.fixedFamily
                                        font.pointSize: Type.caption
                                        text: "Δ −0.000000"
                                    }
                                    textFormat: Text.PlainText
                                    color: Theme.textSecondary
                                    font.family: Type.fixedFamily
                                    font.pointSize: Type.caption
                                    text: chip.delta
                                }
                                ToolButton {
                                    objectName: "plotChipRemove"
                                    visible: !plot.curvesFixed && !plot.briefChips
                                    Layout.preferredWidth: Type.chipHeight
                                    Layout.preferredHeight: Type.chipHeight
                                    flat: true
                                    padding: 0
                                    focusPolicy: Qt.TabFocus
                                    text: qsTr("×")
                                    Accessible.name: here.byDays ? qsTr("Take %1 off the graph").arg(chip.path)
                                                   : plot.recording ? qsTr("Remove %1 from the Trend").arg(chip.path)
                                                                    : qsTr("Remove %1 from the Plot").arg(chip.path)
                                    Accessible.description: plot.recording ? qsTr("The recording is unchanged.") : qsTr("Its readings are kept.")
                                    ToolTip.visible: hovered || visualFocus
                                    ToolTip.text: here.byDays ? qsTr("Take it off the graph. What is recorded stays.")
                                                : plot.recording ? qsTr("Remove from the Trend; the recording is unchanged")
                                                                 : qsTr("Remove from the Plot; its readings are kept")
                                    onClicked: plot.traces.unplot(chip.path)
                                }
                            }
                            // Its menu: right-click, or the Menu key on its settings.
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: chipMenu.openFor(chip.path)
                            }
                            Accessible.role: Accessible.StaticText
                            Accessible.description: [chip.beyond.length > 0 ? chip.beyond : chip.bounds,
                                                     chip.drawnAs.length > 0 ? qsTr("Drawn %1; the value is the reading").arg(chip.drawnAs) : ""]
                                                    .filter(function(part) { return part.length > 0 }).join(". ")
                            Accessible.name: plot.recording
                                             ? qsTr("%1, %2 at %3").arg(chip.path).arg(chip.shown)
                                                   .arg(plot.axisWords(plot.cursorInView ? view.cursorUtcMs : view.rightUtcMs))
                                             : plot.cursorInView ? qsTr("%1, %2 at %3").arg(chip.path).arg(chip.shown).arg(plot.clockText(view.cursorUtcMs))
                                                                 : qsTr("%1, %2, latest reading").arg(chip.path).arg(chip.shown)
                        }
                    }
                    // "+ Value" (WL-10b): the last chip; a path typed plots it.
                    PlotAddChip {
                        id: addChip
                        visible: plot.adds
                        tracePlot: plot
                        plot: here.feed
                        provider: here.source
                        newPlotAvailable: plot.newPlotAvailable
                        onNewPlot: lines => plot.newPlot(lines)
                        reducedMotion: plot.reducedMotion
                        // Where a drop's curves land (DD-1): their colours, then "+9".
                        landingCount: plotDrop.containsDrag ? plotDrop.count : 0
                        landingColors: plotDrop.containsDrag && plotDrop.count > 0 ? plot.nextColors(Math.min(3, plotDrop.count)) : []
                        available: legend.width
                        // Opened below rows the legend scrolls past: brought into view, and again when chips
                        // came before it or lines under it while it was open.
                        function bringIntoView() {
                            if (open)
                                legendScroll.contentY = Math.max(0, Math.min(y, legend.implicitHeight - legendScroll.height))
                        }
                        onOpenChanged: Qt.callLater(bringIntoView)
                        onYChanged: Qt.callLater(bringIntoView)
                        onHeightChanged: Qt.callLater(bringIntoView)
                    }
                }
            }

            Item {
                objectName: "plotGraph"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: plot.graphMinimumHeight
                // The shared axis' unit above its top value label (VL-3f P0),
                // and what the value labels are in, on hover (P2, P3).
                Label {
                    objectName: "plotAxisTitle"
                    z: 1
                    visible: view.axisTitle.length > 0
                    x: 2
                    y: Math.max(0, view.valuesArea.y - height)
                    text: view.axisTitle
                    textFormat: Text.PlainText
                    color: Theme.textSecondary
                    font.pointSize: Type.caption
                    font.family: Type.fixedFamily
                    Accessible.name: qsTr("Values in %1").arg(view.axisTitle)
                }
                Item {
                    objectName: "plotValueLabelsHover"
                    z: 1
                    x: 0
                    y: view.valuesArea.y
                    width: Math.max(0, view.valuesArea.x)
                    height: view.valuesArea.height
                    visible: !view.stacked && view.axisUnits.length > 0
                    HoverHandler { id: valueLabelsHover }
                    PlainToolTip {
                        objectName: "plotValueLabelsToolTip"
                        visible: valueLabelsHover.hovered
                        delay: 700
                        text: view.axisTitle.length > 0 ? qsTr("Values in %1").arg(view.axisTitle)
                            : qsTr("The numbers are in different units: %1. Stack them (L) to give each its own scale.")
                                  .arg(view.axisUnits.join(", "))
                    }
                }
                TraceView {
                    id: view
                    objectName: "plotView"
                    anchors.fill: parent
                    traces: plot.traces
                    colors: plot.curveColors
                    gridColor: Theme.outlineVariant
                    labelColor: Theme.textSecondary
                    cursorColor: Theme.textMuted
                    // A row of its own under the time labels for the chips.
                    bottomInset: Type.chipHeight + Type.tight
                    // A bool's or an enum's lane, a row high.
                    laneHeight: Type.rowHeight
                    laneFillColor: Theme.neutralContainer
                    laneTextColor: Theme.textPrimary
                    gapColor: here.byDays ? Theme.surfaceBar : Theme.surfaceAlternate
                    gapLineColor: here.byDays ? Theme.outline : "transparent"
                    gapWrongColor: here.byDays ? Theme.warning : "transparent"
                    dated: here.byDays
                    referenceColor: Theme.info
                    dotRingColor: Theme.surfaceWindow
                    // The box's size on a chip, as the cursor's time is.
                    chipColor: Theme.surface
                    chipHeight: Type.chipHeight
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    visible: plot.plotted.length > 0 && !plot.waiting
                    // The user's choice, and never with animations off.
                    glide: !plot.reducedMotion && (plot.traces === null || plot.traces.glide)
                    // Space and H hold or follow only where Follow is offered.
                    followable: plot.followable
                    // The graph's menu: a right click, at the pointer.
                    onContextMenuRequested: (position) => {
                        graphMenu.at = position.x
                        graphMenu.popup(view, position.x, position.y)
                    }
                    // The graph's menu from the keyboard.
                    Keys.onPressed: (event) => {
                        const plain = event.modifiers === Qt.NoModifier || event.modifiers === Qt.KeypadModifier
                        if (here.byDays && plain) {
                            const at = event.key - Qt.Key_1
                            event.accepted = true
                            if (at >= 0 && at < plot.spans.length)
                                here.chooseSpan(plot.spans[at].seconds)
                            else if (event.key === Qt.Key_D)
                                here.showDay(plot.cursorInView ? view.cursorUtcMs : here.lookedAt())
                            else if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown)
                                here.turn(event.key === Qt.Key_PageUp ? -1 : 1)
                            else
                                event.accepted = false
                            if (event.accepted)
                                return
                            // What comes next is said: by the keys nothing else shows it.
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                Qt.callLater(here.sayReference)
                        }
                        if (event.key === Qt.Key_M && event.modifiers === Qt.NoModifier) {
                            plot.measuring = !plot.measuring
                            event.accepted = true
                            return
                        }
                        if (event.key === Qt.Key_L && event.modifiers === Qt.NoModifier) {
                            plot.toggleStack()
                            event.accepted = true
                            return
                        }
                        if (event.key === Qt.Key_C && (event.modifiers & Qt.ControlModifier)) {
                            if (event.modifiers & Qt.ShiftModifier)
                                plot.copyValues()
                            else
                                plot.copyPicture()
                            event.accepted = true
                            return
                        }
                        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                            graphMenu.at = -1
                            graphMenu.popup(view, view.plotArea.x + Type.padding, view.plotArea.y + Type.padding)
                            event.accepted = true
                        }
                    }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: {
                        if (here.byDays)
                            return (plot.plotted.length === 1 ? qsTr("History of 1 value") : qsTr("History of %1 values").arg(plot.plotted.length))
                                   + (plot.runName.length > 0 ? qsTr(", run of %1").arg(plot.runName) : "")
                        if (plot.recording) {
                            if (plot.runName.length === 0)
                                return plot.plotted.length === 1 ? qsTr("Trend of 1 value") : qsTr("Trend of %1 values").arg(plot.plotted.length)
                            return plot.plotted.length === 1 ? qsTr("Trend of 1 value, run of %1").arg(plot.runName)
                                                             : qsTr("Trend of %1 values, run of %2").arg(plot.plotted.length).arg(plot.runName)
                        }
                        const state = view.following ? qsTr("following")
                                                      : qsTr("%1 behind").arg(plot.behindWords(view.behindSeconds))
                        return plot.plotted.length === 1 ? qsTr("Plot of 1 value, %1").arg(state)
                                                         : qsTr("Plot of %1 values, %2").arg(plot.plotted.length).arg(state)
                    }
                    Accessible.description: qsTr("Drag moves the picture; the wheel zooms the time, Control and the wheel the values; Shift and the wheel move the time; a right-drag or Control and a drag zoom to a box; a double-click or F fits everything. Arrows pan, plus and minus zoom, Shift+arrows step the cursor, Enter pins a reference, Home goes to the oldest reading, End follows, 1 to 4 choose the span; Up and Down move the values, Control with them zooms the values, A fits them again, Shift+A with their limits; L stacks the numbers in lanes of their own.")
                                            + (here.byDays ? " " + qsTr("D shows the whole day, Page Up and Page Down the one before and the one after.") : "")
                }
                // A day under the graph shows the whole of it: from a week one press leads to the 19th.
                Repeater {
                    // By their number: the picture moves on many times a second, and a press takes longer.
                    model: here.byDays && view.visible && !view.fromStart ? view.dayLabels.length : 0
                    Item {
                        id: dayLink
                        required property int index
                        readonly property var day: view.dayLabels[index] || ({ rect: Qt.rect(0, 0, 0, 0), text: "", utcMs: 0, untilUtcMs: 0 })
                        objectName: "plotDay"
                        x: day.rect.x
                        y: day.rect.y
                        width: day.rect.width
                        height: day.rect.height
                        Rectangle {
                            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
                            width: dayWords.advanceWidth
                            height: 1
                            color: dayHover.hovered ? Theme.textPrimary : Theme.outline
                        }
                        TextMetrics { id: dayWords; font: view.font; text: dayLink.day.text }
                        HoverHandler { id: dayHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: view.showBetween(dayLink.day.utcMs, dayLink.day.untilUtcMs) }
                        PlainToolTip {
                            visible: dayHover.hovered
                            delay: 500
                            text: qsTr("Show the whole of %1").arg(dayLink.day.text)
                        }
                        Accessible.role: Accessible.Link
                        Accessible.name: qsTr("Show the whole of %1").arg(day.text)
                        Accessible.onPressAction: view.showBetween(day.utcMs, day.untilUtcMs)
                    }
                }
                // The keys are on the graph: the lists' focus frame round it.
                Rectangle {
                    objectName: "plotFocus"
                    visible: view.visible && view.activeFocus
                    x: view.plotArea.x - 1
                    y: view.plotArea.y - 1
                    width: view.plotArea.width + 2
                    height: view.plotArea.height + 2
                    color: "transparent"
                    border.width: 2
                    border.color: Theme.focusRing
                    Accessible.ignored: true
                }
                // A gap band too narrow for its caption says it on hover.
                PlainToolTip {
                    objectName: "plotGapTip"
                    visible: view.hoverGap.length > 0
                    delay: 300
                    x: view.hoverGapX + Type.padding
                    y: view.plotArea.y + Type.chipHeight
                    text: view.hoverGap
                }
                // What each axis' labels do, said on hover: the menu and the
                // graph's description say it too.
                PlainToolTip {
                    objectName: "plotValuesTip"
                    visible: view.visible && view.hoverRegion === "values"
                    delay: 700
                    x: view.plotArea.x + Type.tight
                    y: view.valuesArea.y + (view.valuesArea.height - height) / 2
                    text: qsTr("Drag to move the values, wheel to zoom them, double-click to fit them (A).")
                }
                PlainToolTip {
                    objectName: "plotTimeTip"
                    visible: view.visible && view.hoverRegion === "time"
                    delay: 700
                    x: view.plotArea.x + (view.plotArea.width - width) / 2
                    y: view.plotArea.y + view.plotArea.height - height - Type.tight
                    text: plot.recording ? qsTr("Drag to move the time, wheel to zoom it, double-click to show the whole run (4).")
                                         : qsTr("Drag to move the time, wheel to zoom it, double-click to show everything kept (4).")
                }
                // Values zoomed or panned by hand on the shared axis: a way
                // back to fitting them. Stacked, each lane has its own.
                Basic.Button {
                    id: autoValues
                    objectName: "plotAuto"
                    visible: view.visible && !view.valueAuto && view.numberLanes.length === 0
                    x: view.valuesArea.left + Type.padding
                    y: view.valuesArea.top + Type.padding
                    height: Type.chipHeight
                    padding: Type.tight
                    leftPadding: Type.padding
                    rightPadding: Type.padding
                    focusPolicy: Qt.TabFocus
                    font.pointSize: Type.caption
                    text: qsTr("Auto (A)")
                    onClicked: view.autoValues()
                    Accessible.name: qsTr("Fit the values again")
                    Accessible.description: qsTr("A, or a double-click on the value labels")
                    contentItem: Text {
                        text: autoValues.text
                        font: autoValues.font
                        color: Theme.textPrimary
                        Accessible.ignored: true
                    }
                    background: Rectangle {
                        radius: Type.radius
                        color: autoValues.down ? Theme.statePressed : autoValues.hovered ? Theme.stateHover : Theme.surface
                        border.width: autoValues.visualFocus ? 2 : 1
                        border.color: autoValues.visualFocus ? Theme.focusRing : Theme.outline
                    }
                }
                // Stacked: a lane whose values are by hand says so after its
                // name, and fits them again on a click. A fits every lane.
                Repeater {
                    // By count, so the chips stay while the lanes redraw.
                    model: view.visible ? view.numberLanes.length : 0
                    delegate: Basic.Button {
                        id: laneAuto
                        required property int index
                        readonly property var lane: view.numberLanes[index] || ({})
                        readonly property string path: lane.path !== undefined ? lane.path : ""
                        objectName: "plotLaneAuto_" + path
                        visible: lane.manual === true
                        x: lane.nameRect ? lane.nameRect.x + lane.nameRect.width + Type.tight : 0
                        y: lane.nameRect ? lane.nameRect.y : 0
                        height: Type.chipHeight
                        padding: Type.tight
                        leftPadding: Type.padding
                        rightPadding: Type.padding
                        focusPolicy: Qt.TabFocus
                        font.pointSize: Type.caption
                        text: qsTr("Auto")
                        onClicked: view.autoLane(path)
                        Accessible.name: qsTr("Fit the values of %1 again").arg(path)
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 700
                        ToolTip.text: qsTr("Fit this lane's values again. A fits every lane.")
                        contentItem: Text {
                            text: laneAuto.text
                            font: laneAuto.font
                            color: Theme.textPrimary
                            Accessible.ignored: true
                        }
                        background: Rectangle {
                            radius: Type.radius
                            color: laneAuto.down ? Theme.statePressed : laneAuto.hovered ? Theme.stateHover : Theme.surface
                            border.width: laneAuto.visualFocus ? 2 : 1
                            border.color: laneAuto.visualFocus ? Theme.focusRing : Theme.outline
                        }
                    }
                }
                // Fitted to one curve: says which, on a chip so it reads over
                // the curves.
                Rectangle {
                    objectName: "plotFittedChip"
                    visible: view.visible && view.valueAuto && view.focusedPath.length > 0 && view.numberLanes.length === 0
                    x: view.valuesArea.left + Type.padding
                    y: view.valuesArea.top + Type.padding
                    width: fitted.implicitWidth + 2 * Type.padding
                    height: Type.chipHeight
                    radius: Type.radius
                    color: Theme.surface
                    border.color: Theme.outlineVariant
                    Label {
                        id: fitted
                        objectName: "plotFitted"
                        anchors.centerIn: parent
                        color: Theme.textSecondary
                        font.pointSize: Type.caption
                        text: qsTr("Fitted to %1").arg(view.focusedPath)
                    }
                }
                // The reference's time, under the axis where it is pinned.
                Rectangle {
                    id: referenceChip
                    objectName: "plotReferenceChip"
                    // Merged into the end's chip while the two would collide.
                    visible: view.visible && view.referenceShown && plot.onPlot(view.referenceX) && !endChip.merged
                    width: referenceText.implicitWidth + 2 * Type.padding
                    height: Type.chipHeight
                    // Under its line, beside the axis switch if it would cover it.
                    x: plot.chipX(view.referenceX, width, parent.width, [timeAxis])
                    y: view.height - height
                    radius: Type.radius
                    color: Theme.infoContainer
                    border.color: Theme.info
                    Text {
                        id: referenceText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        font.family: Type.fixedFamily
                        font.pointSize: Type.caption
                        color: Theme.textPrimary
                        text: plot.clockText(view.referenceUtcMs)
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Reference at %1").arg(referenceText.text)
                    Accessible.description: qsTr("Escape removes it.")
                }
                // The end's time under the axis: how long after the reference,
                // then the time of day, beside the reference's chip.
                Rectangle {
                    id: endChip
                    objectName: "plotEndChip"
                    visible: view.visible && view.endShown && plot.onPlot(view.endX)
                    width: endText.implicitWidth + 2 * Type.padding
                    height: Type.chipHeight
                    // Both pins crowd the axis: the lines are closer than their
                    // two chips are wide, or the two chips and the axis switch
                    // do not fit side by side. Then this chip stands for both
                    // ("Δ 0.4 s · 14:14:17.875") and the reference's is not shown.
                    readonly property bool merged: view.visible && view.referenceShown && view.endShown
                        && plot.onPlot(view.referenceX) && plot.onPlot(view.endX)
                        && (Math.abs(view.endX - view.referenceX) < (referenceChip.width + width) / 2 + 8
                            || referenceChip.width + width + timeAxis.width + 3 * 4 + Type.tight > parent.width)
                    x: merged ? plot.chipX((view.endX + view.referenceX) / 2, width, parent.width, [timeAxis])
                              : plot.chipX(view.endX, width, parent.width, [referenceChip, timeAxis])
                    y: view.height - height
                    radius: Type.radius
                    color: Theme.infoContainer
                    border.color: Theme.info
                    readonly property real afterMs: view.endUtcMs - view.referenceUtcMs
                    Text {
                        id: endText
                        objectName: "plotEndText"
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        font.family: Type.fixedFamily
                        font.pointSize: Type.caption
                        color: Theme.textPrimary
                        text: qsTr("Δ %1 · %2").arg(plot.spanText(endChip.afterMs)).arg(plot.clockText(view.endUtcMs))
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: endChip.afterMs >= 0
                                     ? qsTr("End at %1, %2 after the reference").arg(plot.clockText(view.endUtcMs))
                                           .arg(plot.spanText(endChip.afterMs))
                                     : qsTr("End at %1, %2 before the reference").arg(plot.clockText(view.endUtcMs))
                                           .arg(plot.spanText(-endChip.afterMs))
                    Accessible.description: qsTr("Escape removes it.")
                }
                // The cursor's time under the axis: how long ago while following,
                // the time since the reference once one is pinned.
                Rectangle {
                    objectName: "plotCursorChip"
                    // On the end, the end's chip says it all.
                    visible: view.visible && view.cursorShown && plot.onPlot(view.cursorX)
                             && !(endChip.visible && view.cursorUtcMs === view.endUtcMs)
                    width: cursorText.implicitWidth + 2 * Type.padding
                    height: Type.chipHeight
                    // Centred on its line, but never over the reference's or
                    // the end's chip or the axis switch: beside them, 4 px apart.
                    x: plot.chipX(view.cursorX, width, parent.width, [referenceChip, endChip, timeAxis])
                    y: view.height - height
                    radius: Type.radius
                    color: Theme.surface
                    border.color: Theme.outline
                    Text {
                        id: cursorText
                        objectName: "plotCursorText"
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        font.family: Type.fixedFamily
                        font.pointSize: Type.caption
                        color: Theme.textPrimary
                        text: {
                            // From the start: the time since it, then the time
                            // of day; a recorded run on the time of day says both too.
                            const since = plot.sinceText(view.cursorUtcMs - view.originUtcMs)
                            const at = view.fromStart ? qsTr("%1 · %2").arg(since).arg(plot.clockText(view.cursorUtcMs))
                                     : plot.recording && !here.byDays ? qsTr("%1 · +%2").arg(plot.clockText(view.cursorUtcMs)).arg(since)
                                                      : plot.clockText(view.cursorUtcMs)
                            if (view.referenceShown)
                                return qsTr("Δ %1 · %2").arg(plot.spanText(view.cursorUtcMs - view.referenceUtcMs)).arg(at)
                            if (view.following && plot.followable)
                                return qsTr("%1 · %2 ago").arg(at).arg(plot.agoText(view.cursorAgoSeconds))
                            return at
                        }
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: view.referenceShown
                                     ? qsTr("Cursor at %1, %2 from the reference").arg(plot.clockText(view.cursorUtcMs))
                                           .arg(plot.spanText(view.cursorUtcMs - view.referenceUtcMs))
                                     : plot.recording ? qsTr("Cursor at %1 seconds from run start, %2")
                                                            .arg(((view.cursorUtcMs - view.originUtcMs) / 1000).toFixed(3))
                                                            .arg(plot.clockText(view.cursorUtcMs))
                                     : view.following ? qsTr("Cursor at %1, %2 seconds ago").arg(plot.clockText(view.cursorUtcMs))
                                                            .arg(view.cursorAgoSeconds.toFixed(1))
                                                      : qsTr("Cursor at %1").arg(plot.clockText(view.cursorUtcMs))
                }
                // Held: how far behind the newest reading, and a way back to it.
                Basic.Button {
                    id: behind
                    objectName: "plotBehind"
                    visible: view.visible && !view.following && plot.followable
                    x: view.plotArea.right - width - Type.padding
                    y: view.plotArea.top + Type.padding
                    height: Type.chipHeight
                    padding: Type.tight
                    leftPadding: Type.padding
                    rightPadding: Type.padding
                    focusPolicy: Qt.TabFocus
                    font.pointSize: Type.caption
                    readonly property bool atNewest: view.behindSeconds < 0.5 || view.plotArea.width < 240
                    text: atNewest ? qsTr("Follow (End)")
                                   : qsTr("%1 behind · Follow (End)").arg(plot.behindText(view.behindSeconds))
                    Accessible.name: atNewest ? qsTr("Follow the newest readings")
                                              : qsTr("%1 behind. Follow the newest readings").arg(plot.behindWords(view.behindSeconds))
                    Accessible.description: qsTr("End")
                    onClicked: view.follow()
                    // A chip over the plot, not a toolbar button: the time in the
                    // fixed face, the way back in the primary text colour.
                    contentItem: Row {
                        spacing: 0
                        Text {
                            visible: !behind.atNewest
                            text: plot.behindText(view.behindSeconds) + " " + qsTr("behind") + " · "
                            font.family: Type.fixedFamily
                            font.pointSize: Type.caption
                            color: Theme.textSecondary
                            Accessible.ignored: true
                        }
                        Text {
                            text: qsTr("Follow (End)")
                            font.pointSize: Type.caption
                            color: Theme.textPrimary
                            Accessible.ignored: true
                        }
                    }
                    background: Rectangle {
                        radius: Type.radius
                        color: behind.down ? Theme.statePressed : behind.hovered ? Theme.stateHover : Theme.surface
                        border.width: behind.visualFocus ? 2 : 1
                        border.color: behind.visualFocus ? Theme.focusRing : Theme.outline
                    }
                }
                // The time axis: the time of day, or since reading started (LP-1h).
                Basic.Button {
                    id: timeAxis
                    objectName: "plotTimeTitle"
                    visible: view.visible
                    anchors.right: parent.right
                    anchors.rightMargin: Type.tight
                    anchors.bottom: parent.bottom
                    flat: true
                    focusPolicy: Qt.TabFocus
                    padding: Type.tight
                    leftPadding: Type.padding
                    rightPadding: Type.padding
                    font.pointSize: Type.caption
                    // The last to give way: "Clock ▾" and "Start ▾" when the
                    // Plot is at its narrowest; its accessible name stays.
                    readonly property bool brief: plot.narrowStep >= 4
                    text: (view.fromStart ? (brief ? qsTr("Start") : here.byDays ? qsTr("From the start of the run") : plot.recording ? qsTr("From run start (s)") : qsTr("From start"))
                                          : (brief ? qsTr("Clock") : qsTr("Time of day"))) + " ▾"
                    FontMetrics { id: axisMetrics; font: timeAxis.font }
                    contentItem: Text {
                        text: timeAxis.text
                        font: timeAxis.font
                        color: timeAxis.hovered || timeAxis.visualFocus ? Theme.textPrimary : Theme.textSecondary
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Type.radius
                        color: timeAxis.down ? Theme.statePressed : timeAxis.hovered ? Theme.stateHover : "transparent"
                        border.width: timeAxis.visualFocus ? 2 : 0
                        border.color: Theme.focusRing
                    }
                    Accessible.name: !view.fromStart ? qsTr("Time axis: time of day")
                                   : plot.recording ? qsTr("Time axis: from run start") : qsTr("Time axis: from the start of reading")
                    ToolTip.visible: hovered || visualFocus
                    ToolTip.delay: 700
                    ToolTip.text: !view.fromStart ? qsTr("Time this PC received each reading (local time, %1)").arg(ToolTip.visible ? plot.utcOffset() : "")
                                : plot.recording ? qsTr("Time since the run started, at %1 on this PC's clock").arg(plot.clockText(view.originUtcMs))
                                                 : qsTr("Time since reading started, at %1 on this PC's clock").arg(plot.clockText(view.originUtcMs))
                    onClicked: axisMenu.popup(timeAxis, 0, -axisMenu.implicitHeight)
                    Menu {
                        id: axisMenu
                        objectName: "plotAxisMenu"
                        ButtonGroup { id: axisModes }
                        MenuItem {
                            objectName: "plotAxisTimeOfDay"
                            text: qsTr("Time of day")
                            checkable: true
                            checked: !view.fromStart
                            ButtonGroup.group: axisModes
                            onTriggered: view.fromStart = false
                        }
                        MenuItem {
                            objectName: "plotAxisFromStart"
                            text: plot.recording ? qsTr("From run start") : qsTr("From the start of reading")
                            checkable: true
                            checked: view.fromStart
                            ButtonGroup.group: axisModes
                            onTriggered: view.fromStart = true
                        }
                    }
                }
                // Plotted, nothing read yet.
                Label {
                    objectName: "plotWaiting"
                    visible: plot.waiting && !waitingWords.running
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 2 * Type.padding, 360)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: Theme.textSecondary
                    text: plot.waitingText
                }
                // The host's word over the graph: "No readings here. Press All…"
                LinkButton {
                    objectName: "plotMessageLink"
                    z: 1
                    visible: view.visible && plot.message.length > 0 && plot.messageLink.length > 0
                    anchors { top: messageLabel.bottom; horizontalCenter: parent.horizontalCenter }
                    text: plot.messageLink
                    onClicked: plot.messageLinkClicked()
                }
                Label {
                    id: messageLabel
                    objectName: "plotMessage"
                    visible: view.visible && plot.message.length > 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 2 * Type.padding, 360)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: Theme.textSecondary
                    text: plot.message
                    padding: Type.tight
                    background: Rectangle { color: Theme.surfaceWindow; opacity: 0.85; radius: Type.radius }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: plot.message
                }
                // Nothing plotted: how to plot something.
                ColumnLayout {
                    objectName: "plotEmpty"
                    visible: plot.plotted.length === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 2 * Type.padding, 360)
                    spacing: Type.spacing
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.textSecondary
                        text: plot.emptyText
                    }
                    // Rows have no grip: here a user learns that dragging works.
                    Label {
                        objectName: "plotEmptyHint"
                        Layout.fillWidth: true
                        visible: plot.traces !== null && plot.emptyHint.length > 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.textMuted
                        font.pointSize: Type.caption
                        text: plot.emptyHint
                    }
                    // How the graph moves, said once before there is one.
                    Label {
                        objectName: "plotGestureHint"
                        Layout.fillWidth: true
                        visible: plot.traces !== null
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.textMuted
                        font.pointSize: Type.caption
                        text: qsTr("On the graph: drag to move, wheel to zoom, double-click to fit all.")
                    }
                }
            }
        }
    }

    Menu {
        id: graphMenu
        objectName: "plotGraphMenu"
        // Where it was opened on the graph; -1 from the keyboard.
        property real at: -1
        MenuItem {
            objectName: "plotMenuFollow"
            visible: plot.followable
            height: visible ? implicitHeight : 0
            text: qsTr("Follow") + "\t" + qsTr("End")
            checkable: true
            checked: view.following
            onTriggered: {
                view.following = !view.following
                checked = Qt.binding(() => view.following)
            }
        }
        // Smooth while it follows, or a step with the readings for about half
        // the processor's work (PL-3). Where the processor draws it is steps always.
        RowMenuItem {
            objectName: "plotMenuGlide"
            offered: plot.followable && view.canGlide
            able: plot.traces !== null && !plot.reducedMotion
            text: plot.reducedMotion ? qsTr("Move smoothly (animations are off)") : qsTr("Move smoothly")
            checkable: true
            checked: view.glide
            onTriggered: {
                plot.traces.glide = !plot.traces.glide
                checked = Qt.binding(() => view.glide)
            }
        }
        // The double-click's and F's work, findable here.
        MenuItem {
            objectName: "plotMenuFitAll"
            text: qsTr("Fit all") + "\t" + qsTr("F")
            onTriggered: view.fitAll()
        }
        MenuItem {
            objectName: "plotMenuFitValues"
            text: qsTr("Fit values") + "\t" + qsTr("A")
            enabled: !view.valueAuto
            onTriggered: view.autoValues()
        }
        // The device's range and the Watchlist's limits in view (VL-3); on a
        // shared axis the focused curve's, for the lines name no curve.
        RowMenuItem {
            objectName: "plotMenuFitLimits"
            offered: !plot.recording
            text: qsTr("Fit values to limits") + "\t" + qsTr("Shift+A")
            able: view.limitsKnown
            onTriggered: view.fitLimits()
        }
        // Typed numbers for the values: the shared axis, or every lane.
        MenuItem {
            objectName: "plotMenuValueRange"
            text: view.numberLanes.length > 0 ? qsTr("Range of every lane\u2026") : qsTr("Value range\u2026")
            enabled: view.numberLanes.length > 0 || view.valueHigh > view.valueLow
            onTriggered: valueRange.openFor("")
        }
        RowMenuItem {
            objectName: "plotMenuDay"
            offered: here.byDays
            text: qsTr("Show this day") + "\t" + qsTr("D")
            able: plot.plotted.length > 0
            onTriggered: here.showDay(graphMenu.at >= view.plotArea.left
                                      ? view.rightUtcMs - (view.plotArea.right - graphMenu.at) / Math.max(1, view.plotArea.width) * here.inView * 1000 : here.lookedAt())
        }
        MenuItem {
            objectName: "plotMenuBack"
            text: qsTr("Go back") + "	" + qsTr("Backspace")
            enabled: view.canGoBack
            onTriggered: view.goBack()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotMenuPin"
            text: qsTr("Pin reference here") + "\t" + qsTr("Enter")
            enabled: plot.plotted.length > 0
            onTriggered: {
                if (graphMenu.at >= view.plotArea.left)
                    view.setCursorAt(graphMenu.at)
                else if (!view.cursorShown)
                    view.stepCursor(0)
                view.pinReference()
            }
        }
        MenuItem {
            objectName: "plotMenuPinEnd"
            text: qsTr("Pin end here") + "\t" + qsTr("Shift+Enter")
            // Without a reference it pins one first, as Shift and a click do.
            enabled: plot.plotted.length > 0
            onTriggered: {
                if (graphMenu.at >= view.plotArea.left)
                    view.setCursorAt(graphMenu.at)
                else if (!view.cursorShown)
                    view.stepCursor(0)
                view.pinEnd()
            }
        }
        MenuItem {
            objectName: "plotMenuUnpinEnd"
            text: qsTr("Remove end")
            enabled: view.endShown
            onTriggered: view.clearEnd()
        }
        MenuItem {
            objectName: "plotMenuUnpin"
            text: qsTr("Remove reference") + "\t" + qsTr("Esc")
            enabled: view.referenceShown
            onTriggered: view.clearReference()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotMenuMeasure"
            text: qsTr("Measure") + "\t" + qsTr("M")
            checkable: true
            checked: plot.measuring
            onTriggered: {
                plot.measuring = !plot.measuring
                checked = Qt.binding(() => plot.measuring)
            }
        }
        MenuItem {
            objectName: "plotMenuStack"
            text: qsTr("Stack numbers in lanes") + "\t" + qsTr("L")
            checkable: true
            checked: plot.traces !== null && plot.traces.stacked
            // Too many numbers for this height: L says why.
            enabled: plot.traces !== null && (plot.traces.stacked || view.stackFits)
            onTriggered: {
                plot.toggleStack()
                checked = Qt.binding(() => plot.traces !== null && plot.traces.stacked)
            }
        }
        MenuSeparator {}
        // What bounds the values as lines (VL-3). A recording keeps no bounds.
        RowMenuItem {
            objectName: "plotShowLimits"
            offered: !plot.recording
            able: plot.traces !== null
            text: qsTr("Show limit lines")
            checkable: true
            checked: plot.traces !== null && plot.traces.showLimits === true
            onTriggered: {
                plot.traces.showLimits = !plot.traces.showLimits
                checked = Qt.binding(() => plot.traces !== null && plot.traces.showLimits === true)
            }
        }
        MenuItem {
            objectName: "plotShowPoints"
            text: qsTr("Show measurement points")
            checkable: true
            checked: plot.traces !== null && plot.traces.showPoints
            onTriggered: {
                plot.traces.showPoints = !plot.traces.showPoints
                checked = Qt.binding(() => plot.traces !== null && plot.traces.showPoints)
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotMenuNextChange"
            text: qsTr("Next change") + "\t" + qsTr("Ctrl+Right")
            onTriggered: view.stepChange(1)
        }
        MenuItem {
            objectName: "plotMenuPreviousChange"
            text: qsTr("Previous change") + "\t" + qsTr("Ctrl+Left")
            onTriggered: view.stepChange(-1)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotMenuCopyPicture"
            text: qsTr("Copy picture") + "\t" + qsTr("Ctrl+C")
            enabled: plot.plotted.length > 0
            onTriggered: plot.copyPicture()
        }
        MenuItem {
            objectName: "plotMenuCopyValues"
            text: qsTr("Copy values") + "\t" + qsTr("Ctrl+Shift+C")
            enabled: plot.plotted.length > 0
            onTriggered: plot.copyValues()
        }
        // What a host saves of it, each by its name; the item below stands where they go.
        Instantiator {
            model: plot.savings
            onObjectAdded: (at, item) => graphMenu.insertItem(here.placeOf(saveValues) + at, item)
            onObjectRemoved: (at, item) => graphMenu.removeItem(item)
            delegate: MenuItem {
                required property var modelData
                objectName: "plotMenuSaving_" + modelData.what
                text: modelData.text
                onTriggered: plot.savingRequested(modelData.what)
            }
        }
        RowMenuItem {
            id: saveValues
            objectName: "plotMenuSaveValues"
            offered: plot.savings.length === 0
            text: qsTr("Save values as CSV…")
            able: plot.plotted.length > 0
            onTriggered: {
                saveDialog.selectedFile = saveDialog.currentFolder + "/" + plot.csvName()
                saveDialog.open()
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotMenuClearReadings"
            // For ever grey on a recording that has a window of its own.
            visible: !here.byDays
            height: visible ? implicitHeight : 0
            text: qsTr("Clear readings")
            // Of the curves shown only; they stay plotted and start again from
            // the next reading. Not on a recorded run, which is not the Plot's.
            enabled: !plot.recording && !!plot.traces && plot.traces.revision >= 0
                     && plot.plotted.some(path => plot.traces.count(path) > 0)
            onTriggered: plot.traces.clearReadings(plot.plotted.slice())
        }
        MenuItem {
            objectName: "plotMenuRemoveAll"
            text: qsTr("Remove all curves")
            enabled: plot.plotted.length > 0
            // One step to undo; their readings are kept, as with each chip's ×.
            onTriggered: plot.traces.unplotMany(plot.plotted.slice())
        }
    }

    // Value range (S3-E): the values between two typed numbers - the shared
    // axis, a lane (path), or every lane. Opened with what is shown; Enter
    // applies, Esc leaves it; a refusal is said under the fields. Auto or a
    // double-click on the value labels fits them again; Back undoes it.
    Popup {
        id: valueRange
        objectName: "plotValueRange"
        property string path: ""
        property string refusal: ""
        parent: view
        x: Math.round(Math.max(0, (view.width - width) / 2))
        y: Math.round(view.plotArea.y + Type.padding)
        padding: Type.padding
        focus: true
        // "12.5", "-0.003", "1e+21": as JavaScript writes a number, six digits.
        function numberText(value) {
            return String(Number(Number(value).toPrecision(6)))
        }
        // A typed number, a comma taken for the decimal point; NaN when it is not one.
        function typedNumber(typed) {
            const t = typed.trim().replace(",", ".")
            return t.length === 0 ? NaN : Number(t)
        }
        function openFor(target) {
            path = target
            refusal = ""
            let low = view.valueLow, high = view.valueHigh
            const lanes = view.numberLanes
            for (let i = 0; i < lanes.length; ++i)
                if (lanes[i].path === target || (target.length === 0 && i === 0)) {
                    low = lanes[i].low
                    high = lanes[i].high
                }
            fromField.text = numberText(low)
            toField.text = numberText(high)
            open()
            fromField.forceActiveFocus(Qt.PopupFocusReason)
            fromField.selectAll()
        }
        function apply() {
            const low = typedNumber(fromField.text), high = typedNumber(toField.text)
            const why = isNaN(low) || isNaN(high) ? qsTr("Type a number in From and in To.") : view.setValueRange(low, high, path)
            if (why.length > 0) {
                refusal = why
                return
            }
            close()
        }
        background: Rectangle {
            color: Theme.surface
            radius: Type.radius
            border.color: Theme.outline
        }
        contentItem: ColumnLayout {
            spacing: Type.spacing
            Label {
                objectName: "plotValueRangeTitle"
                Layout.fillWidth: true
                Layout.maximumWidth: 360
                text: valueRange.path.length > 0 ? qsTr("Range of %1").arg(valueRange.path)
                    : view.numberLanes.length > 0 ? qsTr("Range of every lane") : qsTr("Value range")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.textPrimary
            }
            RowLayout {
                spacing: Type.spacing
                Label { text: qsTr("From"); color: Theme.textSecondary }
                TextField {
                    id: fromField
                    objectName: "plotValueFrom"
                    Layout.preferredWidth: 110
                    selectByMouse: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    Accessible.name: qsTr("From")
                    onAccepted: valueRange.apply()
                    onTextEdited: valueRange.refusal = ""
                }
                Label { text: qsTr("To"); color: Theme.textSecondary }
                TextField {
                    id: toField
                    objectName: "plotValueTo"
                    Layout.preferredWidth: 110
                    selectByMouse: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    Accessible.name: qsTr("To")
                    onAccepted: valueRange.apply()
                    onTextEdited: valueRange.refusal = ""
                }
            }
            Label {
                objectName: "plotValueRangeRefusal"
                visible: valueRange.refusal.length > 0
                Layout.fillWidth: true
                text: valueRange.refusal
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.error
            }
            RowLayout {
                spacing: Type.spacing
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "plotValueCancel"
                    flat: true
                    text: qsTr("Cancel")
                    onClicked: valueRange.close()
                }
                Button {
                    objectName: "plotValueApply"
                    highlighted: true
                    text: qsTr("Apply")
                    onClicked: valueRange.apply()
                }
            }
        }
    }

    // One menu for a chip: what it was opened on.
    Menu {
        id: chipMenu
        objectName: "plotChipMenu"
        property string path: ""
        readonly property int points: {
            plot.traces ? plot.traces.appearanceRevision : 0
            return plot.traces && path.length > 0 ? plot.traces.points(path) : 0
        }
        function openFor(target) {
            path = target
            popup()
        }
        // From the keyboard, at x and y in the chip or the row. The menu stays the Plot's, as a row's
        // menu stays its panel's (RowMenu.openAt()): the chip can go.
        function openAt(target, on, x, y) {
            path = target
            const at = on.mapToItem(plot, x, y)
            popup(plot, at.x, at.y)
        }
        MenuItem {
            objectName: "plotChipFocus"
            text: view.focusedPath === chipMenu.path ? qsTr("Unfocus") : qsTr("Focus")
            onTriggered: view.focusedPath = view.focusedPath === chipMenu.path ? "" : chipMenu.path
        }
        // The curve's path, as every window copies one (NT-1).
        MenuItem {
            objectName: "plotChipCopyPath"
            text: qsTr("Copy path") + "\t" + qsTr("Alt+Shift+C")
            onTriggered: Clipboard.setText(chipMenu.path)
        }
        // A number's values to typed limits: its lane when stacked, else the
        // shared axis it is drawn on.
        MenuItem {
            objectName: "plotChipValueRange"
            visible: plot.traces !== null && chipMenu.path.length > 0 && !plot.traces.categorical(chipMenu.path)
            height: visible ? implicitHeight : 0
            text: view.numberLanes.length > 0 ? qsTr("Lane range\u2026") : qsTr("Value range\u2026")
            onTriggered: valueRange.openFor(view.numberLanes.length > 0 ? chipMenu.path : "")
        }
        MenuSeparator {}
        ButtonGroup { id: pointModes }
        MenuItem {
            objectName: "plotChipPointsPlot"
            text: qsTr("Points as the Plot")
            checkable: true
            checked: chipMenu.points === 0
            ButtonGroup.group: pointModes
            onTriggered: plot.traces.setPoints(chipMenu.path, 0)
        }
        MenuItem {
            objectName: "plotChipPointsShow"
            text: qsTr("Show points")
            checkable: true
            checked: chipMenu.points === 1
            ButtonGroup.group: pointModes
            onTriggered: plot.traces.setPoints(chipMenu.path, 1)
        }
        MenuItem {
            objectName: "plotChipPointsHide"
            text: qsTr("Hide points")
            checkable: true
            checked: chipMenu.points === 2
            ButtonGroup.group: pointModes
            onTriggered: plot.traces.setPoints(chipMenu.path, 2)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "plotChipMinimum"
            text: qsTr("Go to minimum")
            enabled: plot.traces !== null && !plot.traces.categorical(chipMenu.path)
            onTriggered: {
                const stats = view.statistics(chipMenu.path)
                if (stats.minUtcMs !== undefined)
                    view.putCursorAt(stats.minUtcMs)
            }
        }
        MenuItem {
            objectName: "plotChipMaximum"
            text: qsTr("Go to maximum")
            enabled: plot.traces !== null && !plot.traces.categorical(chipMenu.path)
            onTriggered: {
                const stats = view.statistics(chipMenu.path)
                if (stats.maxUtcMs !== undefined)
                    view.putCursorAt(stats.maxUtcMs)
            }
        }
        MenuSeparator {}
        // A curve the Plot reads itself (RD-1a): into the Watchlist in one
        // step, which then reads it. Not on the Trend, nor without a provider.
        MenuItem {
            objectName: "plotChipWatch"
            readonly property bool held: {
                void (plot.watch ? plot.watch.count : 0)
                return !plot.watch || plot.watch.paths().indexOf(chipMenu.path) >= 0
            }
            visible: !plot.recording && !!plot.watch
            height: visible ? implicitHeight : 0
            enabled: !held
            text: held ? qsTr("In the Watchlist") : qsTr("Add to the Watchlist")
            onTriggered: plot.watch.addPaths([chipMenu.path])
        }
        MenuItem {
            objectName: "plotChipSettingsItem"
            text: qsTr("Curve settings…")
            onTriggered: curveSettings.openFor(chipMenu.path)
        }
        MenuItem {
            objectName: "plotChipRemoveItem"
            visible: !plot.curvesFixed
            height: visible ? implicitHeight : 0
            text: here.byDays ? qsTr("Take off the graph") : plot.recording ? qsTr("Remove from the Trend") : qsTr("Remove from the Plot")
            onTriggered: plot.traces.unplot(chipMenu.path)
        }
    }

    // A curve's settings, in Trend's words: its colour, and the multiplier
    // and offset it is drawn with. Display only: the readings stay.
    Dialog {
        id: curveSettings
        objectName: "plotCurveSettings"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, (parent ? parent.width : 460) - 2 * Type.groupSpacing)
        modal: true
        title: qsTr("%1 curve").arg(path)
        closePolicy: Popup.CloseOnEscape
        property string path: ""
        readonly property bool validColor: /^#[0-9a-fA-F]{6}$/.test(colorField.text.trim())
        readonly property var multiplier: finiteDecimal(multiplierField.text)
        readonly property var offset: finiteDecimal(offsetField.text)
        readonly property bool valid: validColor && multiplier !== null && offset !== null
        function finiteDecimal(text) {
            const clean = text.trim()
            if (!/^[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?$/.test(clean))
                return null
            const value = Number(clean)
            return Number.isFinite(value) ? value : null
        }
        function openFor(target) {
            path = target
            colorField.text = String(view.curveColor(target)).toLowerCase()
            multiplierField.text = String(plot.traces.multiplier(target))
            offsetField.text = String(plot.traces.offset(target))
            open()
        }
        function apply() {
            if (!valid)
                return
            // Its palette colour is kept as no colour of its own.
            const own = colorField.text.trim().toLowerCase()
            const palette = plot.traces.colorIndex(path)
            const color = palette >= 0 && palette < plot.curveColors.length && plot.curveColors[palette] === own ? "" : own
            if (plot.traces.setAppearance(path, color, multiplier, offset))
                close()
        }
        onOpened: {
            multiplierField.forceActiveFocus(Qt.TabFocusReason)
            multiplierField.selectAll()
        }
        contentItem: ColumnLayout {
            spacing: Type.spacing
            Label { text: qsTr("Color"); color: Theme.textSecondary }
            GridLayout {
                Layout.fillWidth: true
                columns: 8
                columnSpacing: Type.tight
                rowSpacing: Type.tight
                Repeater {
                    model: plot.curveColors
                    delegate: ToolButton {
                        id: swatch
                        required property string modelData
                        required property int index
                        objectName: "plotColorPreset_" + index
                        implicitWidth: Type.controlHeight
                        implicitHeight: Type.controlHeight
                        Accessible.name: qsTr("Use color %1").arg(modelData)
                        onClicked: colorField.text = swatch.modelData
                        contentItem: Rectangle {
                            implicitWidth: Type.iconSize
                            implicitHeight: Type.iconSize
                            color: swatch.modelData
                            radius: Type.radius
                            border.width: colorField.text.toLowerCase() === swatch.modelData ? 2 : 0
                            border.color: Theme.textPrimary
                        }
                    }
                }
            }
            TextField {
                id: colorField
                objectName: "plotCurveColor"
                Layout.fillWidth: true
                maximumLength: 7
                selectByMouse: true
                Accessible.name: qsTr("Curve color in hexadecimal")
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Display only: y = k × reading + b")
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: Type.spacing
                rowSpacing: Type.spacing
                Label { text: qsTr("Multiplier k"); color: Theme.textSecondary }
                TextField {
                    id: multiplierField
                    objectName: "plotCurveMultiplier"
                    Layout.fillWidth: true
                    selectByMouse: true
                    Accessible.name: qsTr("Display multiplier k")
                    onAccepted: curveSettings.apply()
                }
                Label { text: qsTr("Offset b"); color: Theme.textSecondary }
                TextField {
                    id: offsetField
                    objectName: "plotCurveOffset"
                    Layout.fillWidth: true
                    selectByMouse: true
                    Accessible.name: qsTr("Display offset b")
                    onAccepted: curveSettings.apply()
                }
            }
            Button {
                objectName: "plotCurveResetTransform"
                text: qsTr("Reset transform")
                flat: true
                Layout.leftMargin: -leftPadding
                onClicked: {
                    multiplierField.text = "1"
                    offsetField.text = "0"
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The readings stay as they were read; the chip and the cursor give them. All plotted numbers share one value axis unless they are stacked in lanes (L).")
                color: Theme.textMuted
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "plotCurveSettingsProblem"
                Layout.fillWidth: true
                visible: text.length > 0
                text: !curveSettings.validColor ? qsTr("Use a six-digit color, for example #58a6ff.")
                    : curveSettings.multiplier === null || curveSettings.offset === null
                        ? qsTr("Enter finite numbers for k and b.") : ""
                textFormat: Text.PlainText
                color: Theme.error
                wrapMode: Text.Wrap
            }
        }
        footer: DialogButtonBox {
            Button {
                objectName: "plotCurveApply"
                text: qsTr("Apply")
                enabled: curveSettings.valid
                DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
                onClicked: curveSettings.apply()
            }
            Button {
                objectName: "plotCurveCancel"
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: curveSettings.close()
            }
        }
    }

    // Rows dragged from the Watchlist or the Device tree (LP-1g3): a frame and
    // what a drop will do.
    DropArea {
        id: plotDrop
        objectName: "plotDrop"
        // A recorded run draws what was recorded: nothing is dropped on it.
        enabled: !plot.recording && !plot.curvesFixed
        anchors.fill: parent
        keys: ["application/x-telemetry-paths"]
        property string words: ""
        // A drop the Plot cannot take is explained on the frame, then refused.
        property bool refused: false
        // The new curves a drop it takes would draw: the "+ Value" chip's
        // landing chips (DD-1).
        property int count: 0
        onEntered: (drag) => {
            let payload = null
            try { payload = JSON.parse(drag.getDataAsString("application/x-telemetry-paths")) } catch (e) {}
            const paths = payload && Array.isArray(payload.paths) ? payload.paths : []
            if (!plot.traces || paths.length === 0) {
                drag.accepted = false
                return
            }
            const plan = plot.dropPlan(payload)
            refused = plan.refused
            words = plan.words
            count = plan.refused ? 0 : plan.count || 0
        }
        onExited: { words = ""; refused = false; count = 0 }
        onDropped: (drop) => {
            let payload = null
            try { payload = JSON.parse(drop.getDataAsString("application/x-telemetry-paths")) } catch (e) {}
            const wasRefused = refused
            const why = words
            words = ""
            refused = false
            count = 0
            // A refusal stays said after the release, on the notice line
            // (no silent failure); the badge's ghost returns (DD-1).
            if (wasRefused) {
                if (why.length > 0)
                    plot.tell(why, "refusal")
                DropGhost.refused(plotDrop, plotDrop.Window.window, drop.x, drop.y, payload, plot.reducedMotion)
                return
            }
            if (plot.dropPaths(payload))
                drop.acceptProposedAction()
        }
        Rectangle {
            objectName: "plotDropFrame"
            anchors.fill: parent
            visible: plotDrop.containsDrag
            color: "transparent"
            border.width: 2
            border.color: plotDrop.refused ? Theme.error : Theme.focusRing
            Row {
                anchors.centerIn: parent
                spacing: Type.tight
                ErrorGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: plotDrop.refused
                }
                Label {
                    objectName: "plotDropText"
                    width: Math.min(implicitWidth, plotDrop.width - Type.padding * 4)
                    wrapMode: Text.Wrap
                    text: plotDrop.words
                    color: plotDrop.refused ? Theme.error : Theme.textPrimary
                    padding: Type.padding
                    background: Rectangle { color: Theme.surface; radius: Type.radius; border.color: Theme.outline }
                }
            }
        }
    }
}
