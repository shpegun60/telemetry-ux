// The Watchlist: the watched values and their latest readings. One toolbar
// row - Read once, Start, the interval and its pace, List | Tree, the number
// format and a ⋯ menu - then one line for what was done last, the column
// titles and the rows: one per value with its whole path, or a tree grouped by
// path with each kind's glyph and indent guides, as Live Expressions shows
// them. The toolbar and the titles stay where they are; only the rows scroll.
// As the panel narrows, the pace leaves the bar first, then "Every", then Read
// once and List | Tree move into ⋯ (WL-9, the designer's of 20 November 2026).
// A value is written in its row; a text the device refuses, or that is no
// value, stays held in it, struck, with what the device holds under it.
// Columns in ⋯ adds Min, Max, Mean and Age after Value (S4-H), over the
// readings the Plot keeps - the last ten minutes - and the time since the
// last one; they give way first as the panel narrows. A row's Limits…
// marks a reading outside them: the value in the warning colour, and
// "Above 50" or "Below 0" in its Status. Copy as table (Ctrl+Shift+C)
// puts the rows on the clipboard tab-separated, a title line first, for a
// spreadsheet (S3-D). A parameter set (S6): ⋯ saves the values that can be
// written as "path = value" lines, or compares the Watchlist with a saved
// set - a Saved column, "Not as saved" in Status - and writes a saved value
// back, one row directly or many through the Batch.
// Presentation only: the caller owns the provider and all I/O. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import "TreeKeys.js" as TreeKeys

ThemedPane {
    id: panel
    // The Watchlist's source and the facets around it (UX-4d), each typed and
    // settable: a host sets them directly and makes no provider, or sets
    // `provider` (a PanelProvider), which supplies their defaults. A panel with
    // no `watch` is an empty Watchlist. The Batch and the Plot are facets too
    // (`batch`, `plot`), read from `provider` the same way.
    property var provider: null
    property WatchValues watch: provider && provider.watch ? provider.watch : null
    // A drag from the Device tree, and the row menu's "Add to Batch".
    property TreeDrops drops: provider && provider.drops ? provider.drops : null
    // The Batch that a parameter set and "Add N defaults" go to: a BatchList.
    property BatchList batch: provider && provider.batch ? provider.batch : null
    // The live Plot that the row menu and Ctrl+P put values on: a PlotFeed.
    property PlotFeed plot: provider && provider.plot ? provider.plot : null
    // What a device declares of a value, for its properties.
    property ValueDeclarations declarations: provider && provider.declarations ? provider.declarations : null
    // The watch's optional abilities; null where it offers none.
    readonly property WatchFormats watchFormats: watch ? watch.formats : null
    readonly property WatchLimits watchLimits: watch ? watch.limits : null
    readonly property WatchSets watchSets: watch ? watch.sets : null
    // Polling is on.
    readonly property bool polling: !!watch && watch.active
    // The polling interval, in milliseconds.
    readonly property int pollInterval: watch ? watch.interval : 0
    // No flashes and no moving progress line: the words still change.
    property bool reducedMotion: Motion.reduced
    // A column's title, at its column's x.
    component ColumnTitle: Label {
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.textSecondary
        font.pointSize: Type.caption
        elide: Text.ElideRight
        Accessible.role: Accessible.ColumnHeader
    }
    // A failure's or a doubt's glyph beside its words: 12 px at 100 %.
    readonly property int markSize: Math.round(Type.bodyPixels * 0.9)

    // ---- WL-9: the last action, held texts, writes, the change mark ----
    // Which of the two kinds of last action shows: a row's write ("write")
    // or what the panel did ("notice"); the newer event wins (D1).
    property string lastEvent: ""
    readonly property string writeLineText: writeRefusalText.length > 0 ? writeRefusalText
        : watch ? watch.writeOutcomeText : ""
    // The Telemetry.Outcome numbers the watch's writeOutcome comes as; the
    // panels do not import the Telemetry elements, and tests/qml_layout holds
    // these to the enum.
    readonly property int outcomeRefused: 3
    // How the last write ended, as the words the panel's states are named by:
    // "writing", "confirmed" (Done), "differs", "unconfirmed" (Unknown),
    // "refused" or "".
    readonly property string writeKind: {
        if (!watch)
            return ""
        if (watch.writing)
            return "writing"
        switch (watch.writeOutcome) {
        case outcomeDone: return "confirmed"
        case outcomeDiffers: return "differs"
        case outcomeUnknown: return "unconfirmed"
        case outcomeRefused: return "refused"
        default: return ""
        }
    }
    // A new write event: one started, one's outcome, or a refusal to write.
    readonly property string writeEventKey: [writeKind, watch ? watch.writeOutcomeAt : 0, writeRefusalText].join("|")
    onWriteEventKeyChanged: {
        if (writeLineText.length === 0)
            return
        lastEvent = "write"
        const kind = writeKind
        if (kind === "confirmed")
            flashWriteTime()
        else if (kind === "refused" && writeRefusalText.length === 0)
            announceRefusal()
    }
    Component.onCompleted: {
        if (writeLineText.length > 0) lastEvent = "write"
        placeBarTail()
    }
    // A confirmed write's time flashes once, as Details' (C5).
    property int writeTimeFlashes: 0
    function flashWriteTime() {
        if (reducedMotion)
            return
        ++writeTimeFlashes
        writeTimeFlash.restart()
    }
    // The row last written from here, for what a screen reader hears when
    // the device refuses it.
    property var lastWrite: null
    function writeRow(item, text) {
        // Another write still runs (an editor Tab opened): the text is held,
        // nothing lost, and the line says why.
        if (!watch || !watch.canWrite) {
            sayNotWritable(item)
            holdRowText(item, text, writeRefusalText.length > 0 ? qsTr("Not written: %1").arg(writeRefusalText)
                                                                 : qsTr("Not written"))
            writeRefusalLeft = true
            return
        }
        lastWrite = { name: item.name, text: text, row: item.index }
        // A text kept by the panel itself goes with a new write of its row.
        if (localHeld[item.name] !== undefined) {
            const next = Object.assign({}, localHeld)
            delete next[item.name]
            localHeld = next
        }
        watch.write(item.sourceRow, text)
    }
    function announceRefusal() {
        if (!lastWrite)
            return
        const item = watchList.itemAtIndex(lastWrite.row)
        const holds = item && item.name === lastWrite.name && item.ok && item.shownText.length > 0 ? item.shownText : ""
        panel.Accessible.announce(holds.length > 0
            ? qsTr("Write refused: %1 = %2. The device holds %3.").arg(lastWrite.name).arg(lastWrite.text).arg(holds)
            : qsTr("Write refused: %1 = %2.").arg(lastWrite.name).arg(lastWrite.text))
    }
    // Texts held by the panel for a provider that holds none, by path.
    property var localHeld: ({})
    function holdRowText(item, text, reason) {
        if (watch && watch.hold(item.sourceRow, text, reason))
            return
        const next = Object.assign({}, localHeld)
        next[item.name] = { text: text, reason: reason }
        localHeld = next
    }
    // Lets go of what a row holds - a text, or a doubtful write's mark (Esc
    // on the row, its menu); true when there was one.
    function dropRowHeld(item) {
        if (!item)
            return false
        let dropped = false
        if (localHeld[item.name] !== undefined) {
            const next = Object.assign({}, localHeld)
            delete next[item.name]
            localHeld = next
            dropped = true
        }
        if ((item.isHeld || item.differs) && watch)
            dropped = watch.dropHeld(item.sourceRow) || dropped
        return dropped
    }
    // The change mark's clock (E5): one 250 ms timer, running only while a
    // row is marked; rows compare their changedAt with now.
    property double markClock: 0
    property double markUntil: 0
    // A row whose reading changed starts the clock; the row itself reads the
    // time, so nothing it depends on changes while it is worked out.
    function noteChange(at) {
        markUntil = Math.max(markUntil, at + 1000)
        if (Date.now() < markUntil && !markTicker.running)
            markTicker.start()
    }
    Timer {
        id: markTicker
        objectName: "watchMarkTimer"
        interval: 250
        repeat: true
        onTriggered: {
            panel.markClock = Date.now()
            if (panel.markClock >= panel.markUntil + 250)
                stop()
        }
    }
    // The tree's current branch, for its brighter guide (the kinds design, E).
    property int guideLevel: -1
    property int guideFrom: 0
    property int guideTo: -1
    function updateGuides() {
        const span = treeView && watchList.currentIndex >= 0 && typeof rows.branchSpan === "function"
            ? rows.branchSpan(watchList.currentIndex) : null
        guideLevel = span ? span.level : -1
        guideFrom = span ? span.from : 0
        guideTo = span ? span.to : -1
    }
    Timer { id: guideTimer; interval: 0; onTriggered: panel.updateGuides() }
    Connections {
        target: panel.rows
        ignoreUnknownSignals: true
        function onCountChanged() { guideTimer.restart() }
        function onRowsMoved() { guideTimer.restart() }
        function onModelReset() { guideTimer.restart() }
        function onTreeChanged() { guideTimer.restart() }
    }
    // The provider's history (UR-1): where its changes go as steps. Ctrl+Z
    // is the window's UndoRouter's; the notice under the toolbar offers the
    // Undo of what the panel just did, and says what an undo of a Watchlist
    // step did, wherever it was taken.
    readonly property var history: watch && watch.history ? watch.history : null
    Connections {
        target: panel.history
        // A format undone or redone may make the Value column wider.
        function onDone() { panel.forgetMeasured() }
    }
    // Optional host workflow (for example, prepare a project recording before
    // starting). Without handlers the existing provider is called directly.
    property var startHandler: null
    property var stopHandler: null
    property bool operationActive: false
    // Why the row asked to write can't be (a value in a Field larger than one
    // write); shown in the outcome line until another row is chosen.
    property string writeRefusalText: ""
    // The refusal is that changes are off: Allow changes stands beside it.
    property bool writeRefusalChanges: false
    // The refusal says why a row editor left by a click or Tab wrote nothing:
    // it outlives the click's own change of row, until the next edit starts.
    property bool writeRefusalLeft: false
    // Why a row's value can't be written now (WL-5), in words: F2 or a
    // double-click on such a row says it.
    function whyNotWritable(item) {
        const name = item.name
        if (item.model.writeRefusal && item.model.writeRefusal.length > 0)
            return item.model.writeRefusal
        if (item.model.writable !== true)
            return qsTr("%1 is read only.").arg(name)
        if (!connected)
            return qsTr("Connect to the device to write %1.").arg(name)
        if (!!watch && !watch.allowMutations)
            return qsTr("Changes are off. Allow changes to write %1.").arg(name)
        if (!!watch && watch.writing)
            return qsTr("A write is in progress; write %1 when it is done.").arg(name)
        return ""
    }
    function openNextWritable(from, forward) {
        for (let i = from + (forward ? 1 : -1); i >= 0 && i < watchList.count; i += forward ? 1 : -1) {
            watchList.positionViewAtIndex(i, ListView.Contain)
            watchList.forceLayout()
            const item = watchList.itemAtIndex(i)
            // Tab goes on to the next editable value even while the write it
            // made still runs; that value's own commit waits its turn (C2).
            if (item && item.isValue && item.editableRow) {
                item.startEdit(true)
                return true
            }
        }
        watchList.forceActiveFocus()
        return false
    }
    function sayNotWritable(item) {
        writeRefusalText = whyNotWritable(item)
        writeRefusalChanges = item.model.writable === true && connected && !!watch && !watch.allowMutations
    }
    function requestStart(polling) {
        if (typeof startHandler === "function") startHandler(polling)
        else if (!watch) return
        else if (polling) watch.start()
        else watch.refresh()
    }
    function requestStop() {
        if (typeof stopHandler === "function") stopHandler()
        else if (watch) watch.stop()
    }
    objectName: "watchlistPane"
    palette.disabled.buttonText: Theme.textDisabled
    palette.disabled.windowText: Theme.textDisabled
    palette.disabled.text: Theme.textDisabled
    property bool expanded: false
    // A host that gives the Watchlist its own dock sets this false: the list is
    // then always open and its title, which folds it, is not shown.
    property bool collapsible: true
    // The rows show when the list is expanded, or always when it cannot fold.
    readonly property bool open: expanded || !collapsible
    // `framed: false` drops the card for a dock.
    property bool framed: true
    // The polling status as a line under the toolbar. A host whose status bar
    // already says it sets this false; advice it would cut short still shows.
    property bool statusShown: true
    // The device cannot read several Fields at once and the Watchlist still
    // asks it to: the status is advice, read whole, in the warning colour.
    readonly property bool readManyAdvice: !!watch && !watch.readManySupported
                                           && watch.requiresExplicitIndividual && !watch.individual

    readonly property bool active: polling || operationActive
    // Rows are added, removed and cleared while polling when the provider
    // takes changes between two reads; the interval and modes still wait.
    readonly property bool changeLocked: polling && !watch.changesWhilePolling
    readonly property int count: watch ? watch.count : 0
    readonly property bool connected: !!watch && watch.connected
    // Some row is on this device (WL-4c).
    readonly property bool readable: !watch || watch.readable
    readonly property bool canRead: connected && count > 0 && readable && !active
    readonly property string statusText: paceText.length > 0 ? paceText
                                       : watch && watch.pending ? qsTr("Reading…")
                                       : watch && watch.status ? watch.status : ""

    // How polling keeps pace with its interval (WL-6), from the provider's
    // watchPace: a line in place of the status from the first completed cycle
    // on, shown even where a host hides the status, since it corrects the
    // interval the toolbar shows; its tooltip; and what a screen reader hears
    // when polling falls behind or catches up. A wait, a failure or a stop
    // still says itself.
    readonly property var pace: watch && watch.pace ? watch.pace : ({})
    readonly property bool paceKnown: typeof pace.cycles === "number" && pace.cycles > 0
    readonly property bool pacePolling: paceKnown && pace.polling === true && polling
    readonly property bool paceBehind: pacePolling && pace.behind === true
    // Continuous, yet slower than its own cycles: other requests went first.
    readonly property bool paceCrowded: pacePolling && pace.intervalMs === 0 &&
                                        pace.achievedPeriodMs >= 1.25 * pace.medianCycleMs
    // Values the device pushes (SUB-1) instead of being polled: how many and
    // how often; stale when none has come for three periods.
    readonly property int pacePushed: pacePolling && typeof pace.pushed === "number" ? pace.pushed : 0
    readonly property bool pushStale: pacePushed > 0 && pace.pushStale === true
    readonly property string pushRefused: pacePolling && typeof pace.pushRefused === "string" ? pace.pushRefused : ""
    // A pushed row's words: its tooltip, and what a screen reader hears.
    readonly property string pushedWords: typeof pace.pushPeriodMs === "number" && pace.pushPeriodMs > 0
        ? qsTr("Pushed by the device every %1").arg(intervalText(pace.pushPeriodMs)) : qsTr("Pushed by the device")
    // Values the device sends with no subscription of ours behind them
    // (SUB-2) - another session's, or its own: the rows marked so now, and
    // such a row's words.
    readonly property int paceUnsolicited: pacePolling && typeof pace.unsolicited === "number" ? pace.unsolicited : 0
    readonly property string unsolicitedWords: qsTr("Sent by the device without a subscription")
    readonly property string paceLine: {
        if (!paceKnown || pace.routine !== true)
            return ""
        if (pacePushed > 0) {
            if (pushStale)
                return qsTr("No push for %1: the pushed values may be old").arg(durationText(pace.sincePushMs))
            const every = intervalText(pace.pushPeriodMs)
            if (pace.values === 0)
                return pacePushed === 1 ? qsTr("1 value pushed every %1").arg(every)
                                        : qsTr("%L1 values pushed every %2").arg(pacePushed).arg(every)
            if (paceBehind)
                return qsTr("%L1 pushed every %2; %L3 polled every %4, not %5").arg(pacePushed).arg(every)
                       .arg(pace.values).arg(intervalText(pace.achievedPeriodMs)).arg(intervalText(pace.intervalMs))
            return qsTr("%L1 pushed every %2; %L3 polled, a cycle takes %4").arg(pacePushed).arg(every)
                   .arg(pace.values).arg(durationText(pace.medianCycleMs))
        }
        const one = pace.values === 1
        const took = durationText(pace.polling ? pace.medianCycleMs : pace.lastCycleMs)
        if (!pace.polling)
            return polling ? "" : one ? qsTr("1 value read in %1").arg(took)
                                                            : qsTr("%L1 values read in %2").arg(pace.values).arg(took)
        if (!pacePolling)
            return ""
        if (paceBehind) {
            const every = intervalText(pace.achievedPeriodMs), asked = intervalText(pace.intervalMs)
            return one ? qsTr("Every %1, not %2: a cycle of 1 value takes %3").arg(every).arg(asked).arg(took)
                       : qsTr("Every %1, not %2: a cycle of %L3 values takes %4").arg(every).arg(asked).arg(pace.values).arg(took)
        }
        if (paceCrowded) {
            const every = durationText(pace.achievedPeriodMs)
            return one ? qsTr("Every %1: a cycle of 1 value takes %2").arg(every).arg(took)
                       : qsTr("Every %1: a cycle of %L2 values takes %3").arg(every).arg(pace.values).arg(took)
        }
        return one ? qsTr("A cycle of 1 value takes %1").arg(took)
                   : qsTr("A cycle of %L1 values takes %2").arg(pace.values).arg(took)
    }
    readonly property string paceTip: {
        if (!paceKnown)
            return ""
        const lines = []
        if (pacePushed > 0) {
            lines.push(pace.values === 0 ? qsTr("The device pushes every value, every %1.").arg(intervalText(pace.pushPeriodMs))
                       : qsTr("The device pushes %L1 values every %2; the others are polled.").arg(pacePushed)
                             .arg(intervalText(pace.pushPeriodMs)))
            if (pace.pushLimit > 0)
                lines.push(qsTr("It pushes up to %L1 values in one subscription.").arg(pace.pushLimit))
            if (pace.pushesMissed > 0)
                lines.push(qsTr("%L1 pushes missed since Start.").arg(pace.pushesMissed))
        } else if (pushRefused.length > 0) {
            lines.push(qsTr("The device refused pushes: %1. Every value is polled.").arg(pushRefused))
        }
        if (paceUnsolicited > 0)
            lines.push(paceUnsolicited === 1 ? qsTr("The device also sends 1 value without a subscription.")
                       : qsTr("The device also sends %L1 values without a subscription.").arg(paceUnsolicited))
        if (pacePushed > 0 && pace.values === 0)
            return lines.join("\n")
        if (pace.polling && pace.intervalMs === 0)
            lines.push(qsTr("Continuous: each cycle starts when the last one ends, after other requests."))
        else if (paceBehind)
            lines.push(qsTr("Every %1, not %2: a cycle due while the last one still runs is skipped.")
                       .arg(intervalText(pace.achievedPeriodMs)).arg(intervalText(pace.intervalMs)))
        else if (pace.polling)
            lines.push(qsTr("Every %1, as asked.").arg(intervalText(pace.intervalMs)))
        const kinds = []
        if (pace.readMany > 0) kinds.push(qsTr("%L1 ReadMany").arg(pace.readMany))
        if (pace.batch > 0) kinds.push(qsTr("%L1 Batch").arg(pace.batch))
        if (pace.fieldRead > 0) kinds.push(qsTr("%L1 FieldRead").arg(pace.fieldRead))
        const exchanges = pace.readMany + pace.batch + pace.fieldRead
        const joined = kinds.length < 2 ? kinds.join("")
                     : kinds.slice(0, -1).join(", ") + qsTr(" and ") + kinds[kinds.length - 1]
        const requests = exchanges === 1 ? qsTr("%1 request").arg(joined) : qsTr("%1 requests").arg(joined)
        lines.push(pace.values === 1 ? qsTr("1 value in %1; the last cycle took %2.").arg(requests).arg(durationText(pace.lastCycleMs))
                                     : qsTr("%L1 values in %2; the last cycle took %3.").arg(pace.values).arg(requests)
                                         .arg(durationText(pace.lastCycleMs)))
        if (pace.again > 0)
            lines.push(qsTr("Written Fields read again: %L1.").arg(pace.again))
        if (paceBehind)
            lines.push(qsTr("Continuous reads as soon as a cycle ends; fewer values make a cycle shorter. Stop to change the interval."))
        return lines.join("\n")
    }
    // A time in words: milliseconds to two significant digits below a
    // second; one decimal up to ten (more only where one would read as the
    // interval); whole seconds up to a minute; then minutes and seconds.
    function durationText(ms) {
        if (!(ms >= 0))
            return ""
        if (ms < 1000)
            return qsTr("%L1 ms").arg(ms < 10 ? Math.round(ms) : Number(ms.toPrecision(2)))
        if (ms < 10000) {
            let seconds = Number((ms / 1000).toFixed(1))
            if (seconds * 1000 === pollInterval && Math.abs(ms - pollInterval) >= 0.5)
                seconds = Number((ms / 1000).toFixed(3))
            return qsTr("%L1 s").arg(seconds)
        }
        if (ms < 60000)
            return qsTr("%L1 s").arg(Math.round(ms / 1000))
        const whole = Math.round(ms / 1000)
        return qsTr("%1 min %2 s").arg(Math.floor(whole / 60)).arg(whole % 60)
    }
    // The line changes at most every two seconds, so a cycle's figure does not
    // flicker; it goes at once when there is nothing to say.
    property string paceText: ""
    property double paceTaken: 0
    onPaceLineChanged: {
        const since = Date.now() - paceTaken
        if (paceLine.length === 0 || paceText.length === 0 || since >= 2000) {
            paceSettle.stop()
            paceText = paceLine
            paceTaken = Date.now()
        } else if (!paceSettle.running) {
            paceSettle.interval = Math.max(1, 2000 - since)
            paceSettle.start()
        }
    }
    Timer {
        id: paceSettle
        onTriggered: {
            panel.paceText = panel.paceLine
            panel.paceTaken = Date.now()
        }
    }
    // Falling behind and catching up are said, at most every 30 s.
    property double paceSaid: 0
    onPaceBehindChanged: {
        if (Date.now() - paceSaid < 30000 || !pacePolling)
            return
        paceSaid = Date.now()
        panel.Accessible.announce(paceBehind
            ? qsTr("Reading every %1, not every %2: a cycle takes %3").arg(intervalText(pace.achievedPeriodMs))
                  .arg(intervalText(pace.intervalMs)).arg(durationText(pace.medianCycleMs))
            : qsTr("Reading every %1 again").arg(intervalText(pace.intervalMs)))
    }
    // With watch boxes in the Device tree a Field is watched by ticking it;
    // without them, by "Watch the selected Field".
    readonly property bool treeBoxes: !!watch && watch.treeBoxes
    // The "+" row, where the watch adds typed paths (WL-4b); what it lists
    // and says is PathCompletion's (WL-10b).
    readonly property bool addAvailable: !!watch && watch.canAddPaths

    // The rows as shown, from the provider: one per value with its whole
    // path, or grouped by path - group, Field, member - folding as the Device
    // tree does (a WatchRows). The view's only: polling, writes and recording
    // are the same in both. The watch keeps the rows, so a fold outlives a
    // closed list.
    readonly property var rows: watch ? watch.shown : null
    readonly property bool treeAvailable: rows !== null
    readonly property bool treeView: rows !== null && rows.tree === true
    // How the numbers are shown (WL-3): the Watchlist's form, and a row's
    // own. The view's only; a write takes any form whatever is shown.
    readonly property bool formatAvailable: !!watchFormats
    readonly property string format: formatAvailable ? watchFormats.format : "original"
    // Each form changes something (WL-9 B1); the same words are the
    // segments' accessible descriptions, so the difference is not hover-only.
    readonly property var formats: [
        { name: "original", text: qsTr("Original"), tip: qsTr("Original: as the type means it (0.1, Idle (2), false (0)), with as many decimals as the device says; chosen for a row alone, with all of them") },
        { name: "dec", text: qsTr("Dec"), tip: qsTr("Dec: every digit a float holds (0.1 shows as 0.100000001); integers and codes as Original") },
        { name: "hex", text: qsTr("Hex"), tip: qsTr("Hex: the bits (0x3DCCCCCD, Idle (0x02))") }
    ]
    function formatWord(name) {
        const found = formats.find(item => item.name === name)
        return found ? found.text : name
    }
    function setFormat(name) {
        if (!formatAvailable || name === format)
            return
        watchFormats.choose(name)
    }
    // Every value back to Original at once (WL-3b): the Watchlist's form and
    // every row's own, those kept for paths not watched now too. One change,
    // which Undo takes back while no form has been chosen since.
    readonly property bool formatsResettable: formatAvailable
    // Whether a value is shown other than as Original; a method of the
    // facet's, so menus ask it as they open.
    function formatsDiffer() {
        return formatsResettable && watchFormats.differ()
    }
    // Where a plain item's label starts in a menu of checkable ones, so the
    // labels line up: a style that draws the check inside the left padding
    // has kept the column there (TelemetryDark), one that draws it at the
    // padding's edge pushes the label past it (Basic).
    function checkColumn(checkable, fallback) {
        if (!checkable)
            return fallback
        return checkable.leftPadding + (checkable.indicator && checkable.indicator.x >= checkable.leftPadding
                                        ? checkable.indicator.width + checkable.spacing : 0)
    }
    function resetFormats() {
        if (!formatsResettable)
            return false
        const result = watchFormats.reset()
        if (!result || result.status !== "ok")
            return false
        forgetMeasured()
        say(result.rows === 1 ? qsTr("Number formats reset to Original; 1 value had its own")
            : result.rows > 1 ? qsTr("Number formats reset to Original; %Ln values had their own", "", result.rows)
            : qsTr("Number formats reset to Original"), typeof result.serial === "number" ? result.serial : 0)
        return true
    }
    // The Value column grows only, until a form is chosen: hex is wider.
    onFormatChanged: forgetMeasured()
    // Gives what row shows - a value, or every value under a node - a format
    // of its own, or "" to follow the Watchlist's.
    function formatRows(row, name) {
        if (!formatAvailable || row < 0)
            return
        const many = onSelection(row)
        const sources = sourcesAt(row)
        if (sources.length === 0)
            return
        let set = false
        const serial = notice.recording(() => { set = watchFormats.setRowFormat(sources, name) })
        if (!set)
            return
        forgetMeasured()
        if (many)
            say(name.length === 0 ? qsTr("%Ln values shown like the Watchlist (%1)", "", sources.length).arg(formatWord(format))
                                  : qsTr("%Ln values shown in %1", "", sources.length).arg(formatWord(name)),
                serial)
    }
    // The selection (WL-2c), kept by the rows by path; the current row is
    // the keyboard's cursor. An action takes the selection when the current
    // row is in a selection of two or more, else the row it is asked for.
    readonly property bool selectable: rows !== null && typeof rows.select === "function"
    readonly property int selectedCount: selectable ? rows.selectedCount : 0
    function onSelection(row) {
        return selectable && selectedCount >= 2 && rows.isSelected(row)
    }
    // The source rows an action at row takes, each once, in the order shown.
    function sourcesAt(row) {
        return onSelection(row) ? rows.selectedSourceRows() : rows ? rows.sourceRows(row) : [row]
    }
    // Makes row current: "select" selects it alone, "extend" from the
    // anchor (Shift), "cursor" moves the cursor only (Ctrl).
    function moveTo(row, how) {
        if (row < 0 || row >= watchList.count)
            return
        const from = watchList.currentIndex
        watchList.currentIndex = row
        if (selectable && how === "extend") {
            if (rows.anchorRow() < 0 && from >= 0 && from !== row)
                rows.select(from)
            rows.selectRange(row)
        } else if (selectable && how === "select") {
            rows.select(row)
        }
        selectionGesture()
        watchList.positionViewAtIndex(row, ListView.Contain)
    }
    // "Show as a picture" was chosen on an array of numbers, or on a number of
    // one: the host shows the array at path, in a TelemetryArrayPanel. The menu
    // has the item only while somebody listens. May still change.
    signal arrayPictureRequested(string path)
    // The row a menu was opened for.
    property int menuRow: -1
    // Everything the menu says of the row is made here, each time: a binding on
    // menuRow alone would keep what an earlier opening on that row number saw.
    function openRowMenu(row, item, x, y) {
        menuRow = row
        rowMenu.item = item
        const many = onSelection(row) ? rows.selectedSourceRows().length : 0
        rowMenu.many = many
        rowMenu.setDiffering = many > 0 ? setDifferences(sourcesAt(row)).length : 0
        rowMenu.setRefusal = rowMenu.setDiffering > 0 ? watchSets.savedRefusal(sourcesAt(row)) : ""
        rowMenu.defaultLines = many > 0 && watchLimits ? watchLimits.defaultLines(sourcesAt(row)) : []
        rowMenu.defaultsRefusal = rowMenu.defaultLines.length > 0 ? watchLimits.defaultsRefusal(sourcesAt(row)) : ""
        const values = plotTraces && rows ? rows.plotValues(row) : []
        rowMenu.plotCount = values.filter(value => value.number).length
        rowMenu.hasProperties = many === 0 && !!item && item.isGroup !== true && !!declarations
        rowMenu.arrayPath = many === 0 && !!item && item.isGroup !== true ? rowMenu.pictureOf(panel, item.name) : ""
        rowMenu.openAt(item, x, y, treeView ? treeAdapter() : null, row)
    }
    // The Tree view as TreeKeys.js and the row's menu take it.
    function treeAdapter() {
        return {
            rows: watchList.count,
            current: watchList.currentIndex,
            setCurrent: r => moveTo(r, "select"),
            hasChildren: r => { const at = watchList.itemAtIndex(r); return !!at && at.branch },
            expanded: r => { const at = watchList.itemAtIndex(r); return !!at && at.expanded },
            expand: r => rows.setExpanded(r, true),
            collapse: r => rows.setExpanded(r, false),
            parent: r => rows.parentRow(r),
            expandUnder: r => rows.setExpandedUnder(r, true),
            collapseUnder: r => rows.setExpandedUnder(r, false),
            collapseAll: () => rows.collapseAll()
        }
    }
    // How many are selected, said once the selection settles; one row moved
    // to is the row's own name, not a count.
    property int announcedCount: 0
    Timer {
        id: selectionAnnounce
        interval: 300
        onTriggered: {
            const n = panel.selectedCount
            const values = n > 1 ? panel.rows.selectedSourceRows().length : 0
            if (!watchList.activeFocus) {
                panel.announcedCount = n
                return
            }
            if (n > 1)
                panel.Accessible.announce(qsTr("%Ln values selected", "", values))
            else if (n === 0 && panel.announcedCount > 1)
                panel.Accessible.announce(qsTr("Selection cleared"))
            panel.announcedCount = n
        }
    }
    // The user's own selection gestures, said once they settle; a change
    // the panel or the provider makes (a removal, a fold) is not said.
    function selectionGesture() {
        if (selectable && watchList.activeFocus)
            selectionAnnounce.restart()
    }
    // What a sort did, said after the menu that asked for it has closed.
    property string sortSaid: ""
    Timer {
        id: sortAnnounce
        interval: 300
        onTriggered: panel.Accessible.announce(panel.sortSaid)
    }
    // The list by name A-Z, or as added; the rows move, the cursor's row
    // stays current and in view.
    readonly property bool sortable: rows !== null && typeof rows.sorted === "boolean"
    readonly property bool sorted: sortable && rows.sorted
    function setSorted(on) {
        if (!sortable || rows.sorted === on)
            return
        rows.sorted = on
        // The view takes the moves at its next layout: now, so the cursor's
        // row is read where it went.
        watchList.forceLayout()
        if (watchList.currentIndex >= 0)
            watchList.positionViewAtIndex(watchList.currentIndex, ListView.Contain)
        sortSaid = on ? qsTr("Sorted by name, A to Z") : qsTr("Back to the order added")
        sortAnnounce.restart()
    }
    // Switches the view; the current value stays current, its parents opened.
    function showTree(tree) {
        if (!rows || tree === treeView)
            return
        const current = watchList.currentIndex
        const sources = current >= 0 ? rows.sourceRows(current) : []
        rows.tree = tree
        const row = sources.length > 0 ? rows.reveal(sources[0]) : -1
        watchList.currentIndex = row
        if (row >= 0)
            watchList.positionViewAtIndex(row, ListView.Contain)
    }
    // The last thing done, in a line under the toolbar: "Removed
    // device.Config.Gain · Undo" (an UndoNotice). Like the Device tree's, it
    // goes once anything changes the Watchlist, the tree or a format - here,
    // in the Device tree, or by a project loaded. Its Undo shows while the
    // step it speaks of is the one Undo would take.
    readonly property int revision: watch ? watch.revision : -1
    function say(text, serial) {
        notice.say(text, serial)
        if (text.length > 0)
            lastEvent = "notice"
        // The notice is what is said, not the selection it left.
        selectionAnnounce.stop()
        announcedCount = selectedCount
    }
    // Stops watching what row shows: a value, or every value under a node, as
    // one change where the provider takes several, said with Undo. Never
    // asked first: Undo brings the rows back, device or not.
    function removeAt(row, own) {
        const many = own !== true && onSelection(row)
        const sources = many ? sourcesAt(row) : rows ? rows.sourceRows(row) : [row]
        if (sources.length === 0 || changeLocked)
            return
        // A selection is named by its count: its rows may be out of view.
        const item = many ? null : watchList.itemAtIndex(row)
        const label = item ? item.name : ""
        if (!watch)
            return
        const result = watch.removeRows(sources)
        if (!result || result.status !== "ok" || result.changed === 0)
            return
        selectCurrent()
        say(many ? qsTr("Removed %Ln values", "", result.changed)
            : sources.length === 1 || label.length === 0
            ? (label.length > 0 ? qsTr("Removed %1").arg(label) : qsTr("Removed %L1").arg(result.changed))
            : qsTr("Removed %L1 values of %2").arg(result.changed).arg(label),
            typeof result.serial === "number" ? result.serial : 0)
    }
    // Clear the Watchlist: every value, one step, never asked first.
    function clearAll() {
        if (count === 0 || changeLocked)
            return
        const cleared = count
        const serial = notice.recording(() => { if (watch) watch.clear() })
        if (count === 0)
            say(qsTr("Cleared %Ln values", "", cleared), serial)
    }
    // After a removal the row the cursor moved to is the one selected.
    function selectCurrent() {
        if (selectable && watchList.currentIndex >= 0)
            rows.select(watchList.currentIndex)
        announcedCount = selectedCount
    }
    // Copies what row shows: "path = value" lines (Ctrl+C), the paths
    // alone (Alt+Shift+C), or the value alone.
    function copyRows(row, what) {
        if (row < 0)
            return false
        const item = watchList.itemAtIndex(row)
        let text = ""
        if (what === "value")
            text = item && item.isValue ? item.shownText : ""
        else if (onSelection(row))
            text = rows.selectedLines(what === "paths")
        else if (rows)
            text = rows.lines(row, what === "paths")
        else if (item)
            text = what === "paths" || item.shownText.length === 0 ? item.name : item.name + " = " + item.shownText
        if (text.length === 0)
            return false
        clipboardHelper.text = text
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        const lines = text.split("\n").length
        say(what === "value" ? qsTr("Copied the value of %1").arg(item.name)
            : lines === 1 ? qsTr("Copied %1").arg(what === "paths" ? text : item ? item.name : text)
            : what === "paths" ? qsTr("Copied %L1 paths").arg(lines)
            : qsTr("Copied %L1 values").arg(lines), 0)
        return true
    }

    // What a row's drag carries (LP-1g3): its values' paths - every value under
    // a node, the selection's when the row is in it - for the Plot, the Batch
    // or another Watchlist.
    function dragPaths(row) {
        if (!rows || row < 0)
            return []
        const text = onSelection(row) ? rows.selectedLines(true) : rows.lines(row, true)
        return text.length > 0 ? text.split("\n") : []
    }
    // A drop of paths from the Device tree adds them, as the "+" row would.
    // A drop of rows picked in the Device tree (section 16): every value
    // under them, at any depth, as one step; Commands and Services left out
    // and said. The added rows become the selection in the List; a dropped
    // group becomes current in the Tree, open one level, in view. When
    // everything is watched already, the drop selects those rows.
    function dropItems(items) {
        if (!Array.isArray(items) || items.length === 0 || !drops)
            return false
        const from = count
        const result = drops.drop(items, "watchlist")
        const added = typeof result.added === "number" ? result.added : 0
        say(result.message || result.refusal || "", added > 0 && typeof result.serial === "number" ? result.serial : 0)
        if (!rows)
            return added > 0
        // A list inside the provider's map is a sequence, not an Array.
        if (result.status === "held" && result.rows && result.rows.length > 0) {
            const shown = Array.from(result.rows).map(source => rows.reveal(source)).filter(row => row >= 0)
            if (shown.length > 0)
                selectShown(shown)
            return false
        }
        if (added <= 0)
            return false
        if (treeView && items.length === 1 && items[0].kind === "group") {
            const row = rows.revealPath(items[0].path)
            if (row >= 0) {
                rows.setExpanded(row, true)
                watchList.currentIndex = row
                if (selectable)
                    rows.select(row)
                watchList.positionViewAtIndex(row, ListView.Contain)
            }
            return true
        }
        const shown = []
        for (let source = from; source < count; ++source) {
            const row = rows.reveal(source)
            if (row >= 0)
                shown.push(row)
        }
        selectShown(shown)
        return true
    }
    // Problems' Go to (VL-3 V1): the watched value at path revealed in the
    // Tree, made current and selected, the list given the keyboard; false
    // when it is not watched.
    function revealPath(path) {
        if (!watch || !rows || typeof rows.reveal !== "function")
            return false
        const source = watch.rowOf(path)
        const row = source >= 0 ? rows.reveal(source) : -1
        if (row < 0)
            return false
        selectShown([row])
        watchList.forceActiveFocus()
        return true
    }
    // The rows given become the selection, the first current and in view.
    function selectShown(shown) {
        if (shown.length === 0)
            return
        shown.sort((a, b) => a - b)
        watchList.currentIndex = shown[0]
        if (selectable) {
            rows.select(shown[0])
            for (let i = 1; i < shown.length; ++i)
                rows.select(shown[i], true)
        }
        watchList.positionViewAtIndex(shown[0], ListView.Contain)
    }
    function dropPaths(payload) {
        if (!payload || payload.from === "watchlist")
            return false
        if (Array.isArray(payload.items) && drops)
            return dropItems(payload.items)
        if (!addAvailable)
            return false
        const result = watch.addPaths(payload.paths || [])
        const added = result && typeof result.added === "number" ? result.added : 0
        say(added === 1 ? qsTr("Added 1 value to the Watchlist") : qsTr("Added %L1 values to the Watchlist").arg(added),
            added > 0 && typeof result.serial === "number" ? result.serial : 0)
        return added > 0
    }
    // Row's values - the selection's, when row is in it - into the Batch
    // (section 16.4, Ctrl+B): one item per value, writing it, as a drop of
    // them does; all or none, one step, said on the line.
    readonly property bool batchAvailable: !!drops
    function batchRows(row) {
        if (!batchAvailable || !rows || row < 0)
            return false
        const text = onSelection(row) ? rows.selectedLines(true) : rows.lines(row, true)
        const items = text.split("\n").filter(path => path.length > 0).map(path => {
            const leaf = path.substring(path.lastIndexOf("/") + 1)
            return { kind: /[.\[]/.test(leaf) ? "member" : "field", path: path }
        })
        if (items.length === 0)
            return false
        const result = drops.drop(items, "batch")
        const added = result.status === "ok" && result.added > 0
        say(result.message || result.refusal || "", added && typeof result.serial === "number" ? result.serial : 0)
        return added
    }
    // The Plot the row menu and Ctrl+P put values on: the provider's live
    // Plot (LP-1), or another a host points it at - the one last used of
    // several (LP-2, WatchTraces.newPlot).
    property var plotTraces: plot ? plot.traces : null
    // Puts row's values - the selection's, when row is in it, or every value
    // under a node - on the Plot, or takes them off when each is on it
    // already (Ctrl+P, the row menu), as one step. Text is refused in words.
    function togglePlot(row) {
        if (!plotTraces || !rows || row < 0)
            return false
        const values = rows.plotValues(row)
        if (values.length === 0)
            return false
        const numbers = values.filter(value => value.number)
        const paths = numbers.map(value => value.path)
        if (numbers.length > 0 && numbers.every(value => plotTraces.isPlotted(value.path))) {
            const off = notice.recording(() => plotTraces.unplotMany(paths))
            say(numbers.length === 1 ? qsTr("%1 is off the Plot; its readings are kept").arg(numbers[0].path)
                                     : qsTr("%L1 values are off the Plot; their readings are kept").arg(numbers.length),
                off)
            return true
        }
        let plotted = null
        const recorded = notice.recording(() => { plotted = plotTraces.plotMany(paths) })
        const added = plotted.added
        const last = plotted.last
        const refusal = plotted.refusal
        const serial = added > 0 ? recorded : 0
        const text = values.length - numbers.length
        if (refusal.length > 0)
            say(refusal, 0)
        else if (text > 0 && values.length === 1)
            say(qsTr("%1 is text; only numbers, booleans and enums are plotted.").arg(values[0].path), 0)
        else if (text > 0)
            say(qsTr("%L1 of %L2 values are text and were not plotted.").arg(text).arg(values.length), 0)
        else
            say(added === 1 ? qsTr("Plotted %1").arg(last)
                            : qsTr("Plotted %L1 values").arg(added), serial)
        return true
    }

    // A row's status in a word or two; the provider's own word is the tooltip.
    // A word not known here is shown as it is.
    function statusWord(status) {
        switch (status) {
        case "Ok": return qsTr("OK")
        case "Pending": return qsTr("Reading…")
        // A row added while polling waits for the next read; that is not a problem.
        case "Not read": case "NotRead": return panel.polling ? qsTr("Next read") : qsTr("Not read")
        case "Stale": return qsTr("Stale")
        // A path this device does not have: a fact, not a failure (WL-4c).
        case "Missing": return qsTr("Not on device")
        case "Unwatchable": return qsTr("Can't watch")
        case "NotFound": return qsTr("Not found")
        case "Unsupported": case "UnsupportedType": return qsTr("Unsupported")
        case "Unavailable": return qsTr("Unavailable")
        case "ReadError": return qsTr("Read error")
        case "MalformedReply": return qsTr("Bad reply")
        }
        // "Refused: <why>", "Failed: <why>": the word here, the why in the
        // row's tooltip (S4-F).
        if (status.startsWith("SubmissionRefused") || status.startsWith("Refused:"))
            return qsTr("Refused")
        if (status.startsWith("Failed:"))
            return qsTr("Failed")
        if (/time(d)?\s*out/i.test(status))
            return qsTr("Timed out")
        return status
    }

    // What gives way first as the panel narrows: "Every", then Read once,
    // then List | Tree. Measured from the controls, so it holds at any zoom;
    // the toolbar's controls are as wide as their text, whatever the style's
    // minimum, so the row holds the same in any host.
    readonly property real barGap: Type.spacing
    readonly property real barBase: (fold.visible ? fold.implicitWidth + barGap : 0)
                                    + start.barWidth + barGap + interval.barWidth
                                    + 2 * barGap + more.implicitWidth
    // The mark of values in a form of their own is always in the row where it
    // can show, clear when it counts nothing, so it moves nothing.
    readonly property bool ownMarkShown: formatsResettable
    readonly property int ownFormatRows: ownMarkShown ? watchFormats.ownCount : 0
    readonly property real ownMarkWidth: ownMarkShown ? ownFormats.implicitWidth + 2 * barGap : 0
    readonly property real formatButtonWidth: formatAvailable ? formatButton.implicitWidth + 2 * barGap + ownMarkWidth : 0
    readonly property real formatSegmentsWidth: formatAvailable ? formatSegments.implicitWidth + 2 * barGap + ownMarkWidth : 0
    // The bar's room: from L to R (WL-9 E1).
    readonly property real barRoom: Math.max(0, availableWidth - Type.padding - scrollReserve)
    // The bar's core is the controls that never leave it. Too wide for the
    // room, the format control and the own-format mark go to a second line
    // under the bar, kept at its right end, instead of past the panel's edge;
    // wide enough, nothing moves (the bar is one line, as it always was).
    readonly property bool barWrapped: barRoom < barCore
    function placeBarTail() {
        const wrapped = barWrapped
        if (ownFormats.parent === (wrapped ? barTail : bar) && formatButton.parent === (wrapped ? barTail : bar))
            return
        if (wrapped) {
            ownFormats.parent = barTail
            formatButton.parent = barTail
            return
        }
        // A bar lays its controls out in the order they were added: put the
        // four of the end back in theirs.
        const ends = [ownFormats, formatSegments, formatButton, more]
        ends.forEach(item => { item.parent = barTail })
        ends.forEach(item => { item.parent = bar })
    }
    onBarWrappedChanged: placeBarTail()
    readonly property bool viewInBar: treeAvailable
                                      && barRoom >= barBase + formatButtonWidth + viewSegments.implicitWidth + barGap
    readonly property real barCore: barBase + (viewInBar ? viewSegments.implicitWidth + barGap : 0) + formatButtonWidth
    readonly property bool readOnceInBar: (viewInBar || !treeAvailable)
                                          && barRoom >= barCore + readOnce.barWidth + barGap
    readonly property bool formatInBar: formatAvailable && readOnceInBar
        && barRoom >= barCore - formatButtonWidth + formatSegmentsWidth + readOnce.barWidth + barGap
    // Every control of the bar at its widest, "Every" included.
    readonly property real barFull: barCore - (formatAvailable ? formatButtonWidth - formatSegmentsWidth : 0)
                                    + readOnce.barWidth + every.implicitWidth + 2 * barGap
    readonly property bool everyShown: readOnceInBar && (formatInBar || !formatAvailable) && barRoom >= barFull
    // The pace beside the interval it qualifies (WL-9 D1), while the bar
    // holds it whole beside every other control; it is the first to leave.
    readonly property bool statusLineShown: (statusShown || readManyAdvice || paceText.length > 0) && statusText.length > 0
    readonly property bool statusWarns: readManyAdvice || ((paceBehind || pushStale) && paceText.length > 0 && statusText === paceText)
    TextMetrics { id: paceMetrics; font.family: panel.font.family; font.pointSize: Type.caption; text: panel.statusText }
    readonly property bool paceInBar: everyShown && statusLineShown && paceText.length > 0 && statusText === paceText
        && barRoom >= barFull + Type.groupSpacing + Math.ceil(paceMetrics.advanceWidth)
                      + (statusWarns ? markSize + Type.spacing : 0)
    // The row family's columns (WL-9 A1-A2): Name, Value, Type, rw, Status
    // and ×, one columnGap apart. Value, Type and Status are as wide as the
    // widest text they have shown, growing only until the list is cleared or
    // the zoom changes, so a reading never makes them jump; rw is two
    // letters. Every column stands at one x on every row (valueX, typeX,
    // accessX, statusX, removeX). The Name column fills up to its cap: the
    // widest name's end plus a gap, or 24 body heights, so in a wide dock the
    // values stay beside their names and the spare room lies after ×. As the
    // room for names shrinks (on the deepest row shown): rw hides first, then
    // Status becomes a glyph whose word is in its tooltip, then names elide
    // down to their floor, then a row's type gives way at its right. Value
    // never narrows below its widest number, Type never hides, nothing
    // scrolls sideways.
    readonly property real columnGap: Type.columnGap
    readonly property real removeColumnWidth: Type.rowHeight
    // R: the rows' right line, clear of the scroll bar.
    readonly property real listWidth: Math.max(0, watchList.width - scrollReserve)
    property real valueSeen: 0
    property real typeSeen: 0
    // The widest type with its scopes cut to "…::" (the review's 14.2).
    property real typeShortSeen: 0
    property real typeShortPending: 0
    property real statusSeen: 0
    property bool accessSeen: false
    property real nameSeen: 0
    property int deepestSeen: 0
    // The widest Min, Max or Mean text shown (S4-H), growing only. The cells
    // report while they are made - when the extra columns appear - so the
    // width changes once, after: extrasFull is still settling then, and a
    // change inside it would feed back into it (a binding loop).
    property real statSeen: 0
    property real statPending: 0
    function noteStat(width) {
        if (width > statSeen && width > statPending) {
            statPending = width
            applyMeasured.restart()
        }
    }
    property real valuePending: 0
    property real typePending: 0
    property real statusPending: 0
    property bool accessPending: false
    property real namePending: 0
    property int deepestPending: 0
    function noteNumber(width) {
        if (width > numberSeen)
            numberSeen = width
    }
    // The device's units (VL-1): a slot of their own right of the values,
    // as wide as the widest unit shown, so digits stand on one edge and
    // units start at one x; 0 wide while no row has a unit. Never gives way.
    property real unitSeen: 0
    // The marks beside a value - pushed by the device, read back otherwise -
    // stand in one slot at the Value column's left edge, never before the
    // first digit: a reading's width changes with every update and a mark
    // there jumped with it. The slot is there once any row has shown a mark,
    // until the list is cleared or zoomed, so the column does not twitch.
    property bool marksSeen: false
    // The rows' writeOutcome is a Telemetry.Outcome. The panels do not import the Telemetry
    // elements, so the three numbers the rows use are named here; they are the enum's own
    // (appended, never renumbered), and a check holds them to it.
    readonly property int outcomeDone: 1
    readonly property int outcomeUnknown: 4
    readonly property int outcomeDiffers: 5
    readonly property real markSlot: marksSeen ? markSize + Type.spacing : 0
    readonly property real unitSlot: unitSeen > 0 ? Math.ceil(unitSeen) + Type.groupSpacing : 0
    function noteUnit(width) {
        if (width > unitSeen)
            unitSeen = width
    }
    function noteShortType(width) {
        if (width > typeShortPending) {
            typeShortPending = width
            applyMeasured.restart()
        }
    }
    function noteMeasured(value, type, status, access) {
        if (value > valuePending || type > typePending || status > statusPending || (access && !accessPending)) {
            valuePending = Math.max(valuePending, value)
            typePending = Math.max(typePending, type)
            statusPending = Math.max(statusPending, status)
            accessPending = accessPending || access
            applyMeasured.restart()
        }
    }
    // A name's right end from the row's left (indent, chevron and glyph
    // included), and its row's depth: the cap and the give-way follow them.
    function noteName(end, depth) {
        if (end > namePending || depth > deepestPending) {
            namePending = Math.max(namePending, end)
            deepestPending = Math.max(deepestPending, depth)
            applyMeasured.restart()
        }
    }
    // Forgets the widths (a cleared list, a new zoom) and asks every row to
    // measure itself again: a type's text never changes, so its row would
    // not report it a second time by itself.
    property int measureEpoch: 0
    function forgetMeasured() {
        valuePending = typePending = statusPending = namePending = typeShortPending = statPending = 0
        deepestPending = 0
        accessPending = false
        valueSeen = typeSeen = statusSeen = numberSeen = nameSeen = typeShortSeen = statSeen = unitSeen = 0
        marksSeen = false
        deepestSeen = 0
        accessSeen = false
        ++measureEpoch
    }
    // Rows report while they are made; the widths change once, after.
    Timer {
        id: applyMeasured
        interval: 0
        onTriggered: {
            panel.valueSeen = Math.max(panel.valueSeen, panel.valuePending)
            panel.typeSeen = Math.max(panel.typeSeen, panel.typePending)
            panel.typeShortSeen = Math.max(panel.typeShortSeen, panel.typeShortPending)
            panel.statusSeen = Math.max(panel.statusSeen, panel.statusPending)
            panel.accessSeen = panel.accessSeen || panel.accessPending
            panel.nameSeen = Math.max(panel.nameSeen, panel.namePending)
            panel.deepestSeen = Math.max(panel.deepestSeen, panel.deepestPending)
            panel.statSeen = Math.max(panel.statSeen, panel.statPending)
        }
    }
    onCountChanged: if (count === 0) forgetMeasured()
    onTreeViewChanged: forgetMeasured()
    Connections {
        target: Type
        function onBodyPixelsChanged() { panel.forgetMeasured() }
    }
    // Numbers never elide: the column is as wide as the widest one, up to
    // more than half of a narrow list.
    property real numberSeen: 0
    // CO-1: the least Value may be - its numbers never elide - and the width
    // the user gave it, never less.
    readonly property real valueLeast: count === 0 ? 0
        : Math.max(Math.round(Type.bodyPixels * 4.2), Math.ceil(numberSeen)) + unitSlot + markSlot
    readonly property real valueColumn: count === 0 ? 0
        : userWidth("value") > 0 ? Math.max(valueLeast, userWidth("value"))
        : Math.max(Math.round(Type.bodyPixels * 4.2),
                   Math.min(Math.ceil(numberSeen), listWidth * 0.55),
                   Math.min(Math.ceil(valueSeen), Type.bodyPixels * 16.5, listWidth * 0.4)) + unitSlot + markSlot
    // Type never hides (WL-9 A2): as wide as the widest type, 3 to 9.6 body
    // heights; a row whose name would drop below its floor takes its room
    // from its own type, which elides at its right, the whole in its tooltip.
    readonly property real typeWideColumn: typeSeen > 0 ? Math.max(Type.bodyPixels * 3, Math.min(Math.ceil(typeSeen), Type.bodyPixels * 9.6)) : 0
    readonly property real typeNarrowColumn: typeShortSeen > 0
        ? Math.max(Type.bodyPixels * 3, Math.min(Math.ceil(typeShortSeen), typeWideColumn)) : typeWideColumn
    QtObject {
        id: columnRules
        // The type the by-room rules count: the user's while he sized it.
        readonly property real typeBasis: panel.userWidth("type") > 0 ? Math.max(panel.typeLeast, panel.userWidth("type")) : panel.typeWideColumn
        // The least width of an extra column: its widest number.
        function extraLeast(name) {
            return name === "age" ? panel.ageColumn : Math.max(Math.ceil(panel.statSeen), Type.bodyPixels * 2)
        }
        // The same beside a value that is drawn with as many digits after the point as its device says: Min and Max as the
        // value is, for they are readings, and Mean with one digit more. text is what stands there, whole what is left out.
        function drawn(path, name, value) {
            const all = panel.statText(value), none = {text: all, whole: ""}
            const count = panel.plotTraces && typeof panel.plotTraces.drawnText === "function" && all.length > 0 ? panel.plotTraces.decimals(path) : -1
            if (count < 0)
                return none
            const text = name === "mean" ? value.toFixed(count + 1).replace(/^-(0(?:\.0*)?)$/, "$1") : panel.plotTraces.drawnText(path, value)
            return text.indexOf("e") >= 0 ? none : {text: text, whole: name === "mean" ? (Number(text) === Number(all) ? "" : all) : panel.plotTraces.wholeText(path, value)}
        }
    }
    // The type scopes give way third (the review's 14.2, after rw and
    // Status, before any name elides): the whole column shows "…::Config"
    // while the deepest name would keep less than 7.2 body heights.
    readonly property bool typeScopesCut: userWidth("type") <= 0 && typeNarrowColumn < typeWideColumn
        && deepestRoom(accessColumn, statusColumn, typeWideColumn) < Type.bodyPixels * 7.2
    readonly property real typeColumn: typeSeen <= 0 ? 0
        : userWidth("type") > 0 ? Math.max(typeLeast, userWidth("type"))
        : typeScopesCut ? typeNarrowColumn : typeWideColumn
    readonly property real typeLeast: Math.round(Type.bodyPixels * 1.5)
    readonly property real accessFull: accessSeen ? Math.round(Type.bodyPixels * 1.05) : 0
    TextMetrics { id: statusTitleMetrics; font.family: panel.font.family; font.pointSize: Type.caption; text: qsTr("Status") }
    readonly property real statusFull: statusSeen > 0 ? Math.ceil(Math.max(statusSeen, statusTitleMetrics.advanceWidth)) : 0
    readonly property real glyphWidth: Math.round(Type.bodyPixels * 1.05)
    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    // The List and the Tree each keep their own, in the host's workspace.
    ColumnArrangement {
        id: columnLayout
        objectName: "watchColumnLayout"
        key: panel.treeView ? "watchlist.tree" : "watchlist.list"
        columns: [
            {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
            {id: "value", title: qsTr("Value"), kind: "number"},
            {id: "saved", title: qsTr("Saved"), kind: "number"},
            {id: "minimum", title: qsTr("Min"), kind: "number"},
            {id: "maximum", title: qsTr("Max"), kind: "number"},
            {id: "mean", title: qsTr("Mean"), kind: "number"},
            {id: "age", title: qsTr("Age"), kind: "number"},
            {id: "range", title: qsTr("Range"), kind: "text"},
            {id: "default", title: qsTr("Default"), kind: "text"},
            {id: "type", title: qsTr("Type"), kind: "text"},
            {id: "access", title: qsTr("rw"), kind: "glyph", optional: true},
            {id: "status", title: qsTr("Status"), kind: "text", optional: true},
            {id: "remove", title: "", kind: "action", anchor: "end"}
        ]
    }
    // The widths the user gave, in pixels at this zoom; a column never takes
    // more than 60 % of the list, so a dock made narrower keeps its names.
    readonly property var userWidths: {
        void columnLayout.revision
        const out = {}
        const order = columnLayout.order
        for (let i = 0; i < order.length; ++i) {
            const ems = columnLayout.widthEms(order[i])
            if (ems > 0)
                out[order[i]] = order[i] === "name" ? ems * Type.bodyPixels : Math.min(ems * Type.bodyPixels, listWidth * 0.6)
        }
        return out
    }
    function userWidth(id) { return userWidths[id] || 0 }
    readonly property var userVisibility: {
        void columnLayout.revision
        return {access: columnLayout.visibility("access"), status: columnLayout.visibility("status")}
    }
    function shownBy(id, automatic) {
        const chosen = userVisibility[id]
        return chosen === "shown" ? true : chosen === "hidden" ? false : automatic
    }
    // The header's columns as laid out now, left to right.
    readonly property var columnCells: {
        const titles = {value: qsTr("Value"), saved: qsTr("Saved"), minimum: qsTr("Min"), maximum: qsTr("Max"),
                        mean: qsTr("Mean"), age: qsTr("Age"), range: qsTr("Range"), "default": qsTr("Default"),
                        type: qsTr("Type"), access: qsTr("rw"), status: qsTr("Status")}
        // Name takes what the others leave while the cap does not bind it; a
        // line never takes from it past where a column would give way for room.
        const nameWidth = Math.max(0, groupX - columnGap - nameXAt(0))
        const spare = deepestRoom(accessColumn, statusColumn, columnRules.typeBasis) - Type.bodyPixels * 7.2
        const holds = (accessColumn > 0 && userVisibility.access !== "shown") || extrasWidth > 0
                      || (statusColumn > glyphWidth && userWidth("status") <= 0)
        const out = [{id: "name", x: nameXAt(0), width: nameWidth, title: qsTr("Name"), movable: false, resizable: true,
                      flex: userWidth("name") <= 0 && fillValueX(accessColumn, statusColumn, typeColumn, extrasWidth) <= nameCap + columnGap,
                      min: holds && spare >= 0 ? Math.max(Type.nameFloor, nameWidth - spare) : Type.nameFloor}]
        const most = listWidth * 0.6
        const least = {value: valueLeast, type: typeLeast, access: accessFull, status: glyphWidth}
        let x = groupX
        for (let i = 0; i < groupColumns.length; ++i) {
            const column = groupColumns[i]
            out.push({id: column.id, x: x, width: column.width, title: titles[column.id] || column.id,
                      movable: true, resizable: true, fixed: column.id === "access", max: most,
                      min: least[column.id] !== undefined ? least[column.id] : columnRules.extraLeast(column.id)})
            x += column.width + columnGap
        }
        return out
    }
    // Where a row's name starts: in the tree after its chevron and its kind
    // glyph (42 + 16 × depth at 100 %), in the list on L.
    function nameXAt(depth) {
        return treeView ? Type.padding + (depth + 1) * Type.indent + Type.iconSize + Type.spacing : Type.padding
    }
    // Where Value starts when the Name column fills: everything after it is
    // as wide as it is, × ending on R. extras: the optional columns' room,
    // their gaps included.
    function fillValueX(access, status, type, extras) {
        return listWidth - removeColumnWidth - columnGap
            - (status > 0 ? status + columnGap : 0) - (access > 0 ? access + columnGap : 0)
            - (type > 0 ? type + columnGap : 0) - (extras > 0 ? extras : 0) - valueColumn
    }
    // The room for names on the deepest row shown, with these columns (the
    // optional ones as shown unless given).
    function deepestRoom(access, status, type, extras) {
        return fillValueX(access, status, type, extras === undefined ? extrasWidth : extras) - columnGap
            - nameXAt(treeView ? deepestSeen : 0)
    }
    // ---- S4-H: Min, Max, Mean and Age after Value ----
    // Chosen in ⋯ > Columns, kept by the rows (WatchRows.columns) so a host
    // keeps them with the view. Numbers right-aligned in the Value's face;
    // as wide as the widest text shown, growing only, at least their title.
    // They give way first, all together, before rw: shown only while the
    // deepest name keeps 7.2 body heights with them.
    readonly property var columnsChosen: rows && rows.columns !== undefined ? rows.columns : []
    // ---- S6: a parameter set ----
    readonly property bool setAvailable: !!watchSets
    readonly property string setName: setAvailable && watchSets.name ? watchSets.name : ""
    readonly property var setValues: setAvailable && watchSets.set ? watchSets.set : ({})
    // The set's values go to the Batch only where the device has one.
    readonly property bool setBatch: batchAvailable && !!batch && batch.supported
    // Every column after Value: Saved while a set is compared with, then the chosen.
    readonly property var columnsShown: {
        const shown = setName.length > 0 ? ["saved"] : []
        for (let i = 0; i < columnsChosen.length; ++i)
            shown.push(columnsChosen[i])
        return shown
    }
    // "path = value" for each value of sources that is not as the set has it.
    function setDifferences(sources) {
        const out = []
        if (!setAvailable || setName.length === 0 || !rows)
            return out
        const cells = rows.cells(sources)
        for (let i = 0; i < cells.length; ++i) {
            const entry = watchSets.entry(sources[i])
            if (entry.differs === true)
                out.push(cells[i].path + " = " + entry.saved)
        }
        return out
    }
    // The saved values of sources that differ, as one Batch step to execute;
    // all or nothing when one is outside its device's range (VL-3b W2).
    function batchDifferences(sources) {
        const lines = setBatch ? setDifferences(sources) : []
        if (lines.length === 0)
            return
        const whole = watchSets.savedRefusal(sources)
        if (whole.length > 0) {
            say(whole, 0)
            return
        }
        const outside = []
        if (watch && rows) {
            const cells = rows.cells(sources)
            for (let i = 0; i < cells.length; ++i) {
                const entry = watchSets.entry(sources[i])
                if (entry.differs === true && watch.rangeRefusal(sources[i], entry.saved).length > 0)
                    outside.push(cells[i].path.substring(cells[i].path.lastIndexOf("/") + 1) + " " + entry.saved)
            }
        }
        if (outside.length > 0) {
            say(qsTr("Not added: %Ln saved values are outside their device's range: %1.", "", outside.length)
                    .arg(outside.slice(0, 3).join(", ") + (outside.length > 3 ? ", \u2026" : "")), 0)
            return
        }
        const result = batch.addPaths(lines)
        say(result.status === "ok" ? qsTr("Added %Ln saved values to the Batch; execute it to write them", "", lines.length)
                                   : (result.message || qsTr("The saved values were not added to the Batch.")),
            result.serial || 0)
    }
    // A value's properties beside its row (VL-3g).
    function showProperties(row) {
        if (!row || !declarations)
            return false
        const facts = declarations.properties(row.name)
        facts.typeText = row.typeText || ""
        facts.accessWords = row.accessWords || ""
        facts.beyondWords = row.rangeBeyond !== 0 ? (row.rangeWords || "") : ""
        valueProperties.value = facts
        const at = row.mapToItem(panel, 0, row.height)
        // Bound to the popup's own size, which settles only once it has laid
        // out these facts: placed from the previous ones it ran past the edge.
        valueProperties.x = Qt.binding(function() {
            return Math.max(0, Math.min(at.x + Type.indent, panel.width - valueProperties.width))
        })
        valueProperties.y = Qt.binding(function() {
            return Math.max(0, Math.min(at.y, panel.height - valueProperties.height))
        })
        valueProperties.open()
        return true
    }
    ValueProperties {
        id: valueProperties
        onClosedBack: watchList.forceActiveFocus()
    }
    function watchMissing() {
        const missing = watchSets.missing()
        if (missing.length === 0)
            return
        const result = watch.addPaths(missing)
        say(result.message || "", result.serial || 0)
    }
    TextMetrics { id: extraTitleMetrics; font.family: panel.font.family; font.pointSize: Type.caption; text: qsTr("Saved") }
    TextMetrics { id: ageMetrics; font.family: panel.font.family; font.pointSize: panel.font.pointSize; text: "59.9 min" }
    readonly property real statColumn: Math.ceil(Math.max(Type.bodyPixels * 3, extraTitleMetrics.advanceWidth, statSeen))
    readonly property real ageColumn: Math.ceil(Math.max(Type.bodyPixels * 3, ageMetrics.advanceWidth))
    // An extra column's width: the user's, never under its widest number,
    // else the automatic one. The widest number is read only for a user's
    // width, so the automatic one follows statColumn alone, as before CO-1.
    function extraWidth(name) {
        const user = userWidth(name)
        if (user <= 0)
            return name === "age" ? ageColumn : statColumn
        return Math.max(columnRules.extraLeast(name), user)
    }
    readonly property real extrasFull: {
        let room = 0
        for (let i = 0; i < columnsShown.length; ++i)
            room += extraWidth(columnsShown[i]) + columnGap
        return count > 0 ? room : 0
    }
    readonly property real extrasWidth: extrasFull > 0
        && deepestRoom(accessFull, statusFull, columnRules.typeBasis, extrasFull) >= Type.bodyPixels * 7.2 ? extrasFull : 0
    // Whether an optional column is chosen but gives way for room.
    readonly property bool extrasHidden: extrasFull > 0 && extrasWidth === 0
    // An optional column's x after Value's end and its gap; -1 when not shown.
    function extraOffset(name) {
        if (extrasWidth <= 0 || columnsShown.indexOf(name) < 0)
            return -1
        return xOf(name) - extrasX
    }
    // ---- S4-H: a value's limits ----
    readonly property bool limitsAvailable: !!watchLimits
    readonly property var limits: limitsAvailable && watchLimits.limits ? watchLimits.limits : ({})
    function openLimits(row) {
        const item = row >= 0 ? watchList.itemAtIndex(row) : null
        if (!limitsAvailable || !item)
            return
        limitsForm.row = row
        limitsForm.many = onSelection(row) ? sourcesAt(row).length : 0
        limitsForm.path = item.name
        // One value: what its device declares, beside the user's own Limits (VL-3 L1).
        limitsForm.unit = limitsForm.many > 0 ? "" : item.unit
        limitsForm.deviceRange = limitsForm.many > 0 ? "" : item.rangeText
        const own = limits[item.name]
        limitsForm.refusal = ""
        lowField.text = own && own.low !== undefined ? statText(own.low) : ""
        highField.text = own && own.high !== undefined ? statText(own.high) : ""
        limitsForm.open()
        lowField.forceActiveFocus(Qt.PopupFocusReason)
        lowField.selectAll()
    }
    // Low and High as typed: a number, a comma taken for the point; empty is
    // no bound (null); undefined for anything else.
    function typedBound(typed) {
        const t = typed.trim().replace(",", ".")
        if (t.length === 0)
            return null
        const n = Number(t)
        return isFinite(n) ? n : undefined
    }
    function applyLimits(clear) {
        const low = clear ? null : typedBound(lowField.text), high = clear ? null : typedBound(highField.text)
        if (low === undefined || high === undefined) {
            limitsForm.refusal = qsTr("Type a number for Low or High, or leave it empty.")
            return
        }
        const sources = sourcesAt(limitsForm.row)
        let result = null
        const serial = notice.recording(() => { result = watchLimits.setLimits(sources, low, high) })
        if (!result || result.status === "refused") {
            limitsForm.refusal = result && result.message ? result.message : qsTr("The limits were not set.")
            return
        }
        limitsForm.close()
        watchList.forceActiveFocus()
        if (result.status === "ok")
            say(low === null && high === null ? qsTr("Limits cleared for %1").arg(limitsForm.what)
                                              : qsTr("Limits set for %1").arg(limitsForm.what), serial)
    }
    // 1 above the high limit, -1 below the low, 0 within or not a number.
    function beyondOf(limit, reading) {
        if (limit === undefined || typeof reading !== "number" || isNaN(reading))
            return 0
        return limit.high !== undefined && reading > limit.high ? 1 : limit.low !== undefined && reading < limit.low ? -1 : 0
    }
    // The user's Limit in words, the number with its unit (VL-3 U5): "Above 50 V".
    function beyondWords(limit, beyond, unit) {
        const bound = beyond > 0 ? statText(limit.high) : beyond < 0 ? statText(limit.low) : ""
        const said = unit && unit.length > 0 && bound.length > 0 ? qsTr("%1 %2").arg(bound).arg(unit) : bound
        return beyond > 0 ? qsTr("Above %1").arg(said) : beyond < 0 ? qsTr("Below %1").arg(said) : ""
    }
    // ---- S3-D: the rows as a table ----
    // A title line, then a line a value, tab-separated: Name, Value, Type,
    // rw, Status, the optional columns chosen and, when any of the values
    // has limits, Low and High. A tab or a line break inside a text becomes
    // a space.
    function tableText(sources) {
        if (!rows || typeof rows.cells !== "function")
            return ""
        const cells = rows.cells(sources)
        if (cells.length === 0)
            return ""
        const chosen = Array.from({length: columnsChosen.length}, (unused, i) => columnsChosen[i])
        const titles = {minimum: qsTr("Min"), maximum: qsTr("Max"), mean: qsTr("Mean"), age: qsTr("Age")}
        let withLimits = false, withUnits = false
        for (let i = 0; i < cells.length; ++i) {
            withLimits = withLimits || limits[cells[i].path] !== undefined
            withUnits = withUnits || (typeof cells[i].unit === "string" && cells[i].unit.length > 0)
        }
        const head = [qsTr("Name"), qsTr("Value")].concat(withUnits ? [qsTr("Unit")] : [],
                     [qsTr("Type"), qsTr("rw"), qsTr("Status")], chosen.map(name => titles[name]))
        if (withLimits)
            head.push(qsTr("Low"), qsTr("High"))
        const clean = text => String(text).replace(/[\t\r\n]+/g, " ")
        const lines = [head.join("\t")]
        for (let i = 0; i < cells.length; ++i) {
            const cell = cells[i]
            const limit = limits[cell.path]
            const beyond = beyondOf(limit, cell.sampleValue)
            const line = [cell.path, cell.value].concat(withUnits ? [cell.unit || ""] : [],
                          [cell.type, cell.access,
                           beyond !== 0 ? beyondWords(limit, beyond, cell.unit) : cell.status.length > 0 ? statusWord(cell.status) : ""])
            const recent = chosen.length > 0 && plotTraces ? plotTraces.recent(cell.path) : null
            const states = recent !== null && plotTraces.categorical(cell.path)
            for (const name of chosen) {
                if (!recent || recent.count === undefined || recent.count === 0)
                    line.push("")
                else if (name === "age")
                    line.push(ageText(Date.now() - recent.lastUtcMs))
                else
                    line.push(states ? "" : statText(recent[name]))
            }
            if (withLimits)
                line.push(limit && limit.low !== undefined ? statText(limit.low) : "",
                          limit && limit.high !== undefined ? statText(limit.high) : "")
            lines.push(line.map(clean).join("\t"))
        }
        return lines.join("\n")
    }
    // The table of the source rows given on the clipboard, said.
    function copyTable(sources) {
        const text = tableText(sources)
        if (text.length === 0)
            return false
        clipboardHelper.text = text
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        clipboardHelper.text = ""
        say(qsTr("Copied %Ln values as a table", "", sources.length), 0)
        return true
    }
    function setColumn(name, on) {
        if (!rows || rows.columns === undefined)
            return
        const next = columnsChosen.filter(known => known !== name)
        if (on)
            next.push(name)
        rows.columns = next
    }
    // A statistic as the column shows it: an integer whole, else six digits.
    function statText(value) {
        if (typeof value !== "number" || !isFinite(value))
            return ""
        return Number.isInteger(value) && Math.abs(value) < 1e15 ? String(value) : String(Number(value.toPrecision(6)))
    }
    // The time since the last reading: "0.4 s", "12 s", "4.5 min", "2 h"; "" with none.
    function ageText(ms) {
        if (typeof ms !== "number" || !isFinite(ms))
            return ""
        const seconds = Math.max(0, ms) / 1000
        if (seconds < 10)
            return qsTr("%1 s").arg(seconds.toFixed(1))
        if (seconds < 60)
            return qsTr("%1 s").arg(Math.floor(seconds))
        if (seconds < 3600)
            return qsTr("%1 min").arg((seconds / 60).toFixed(seconds < 600 ? 1 : 0))
        return qsTr("%1 h").arg((seconds / 3600).toFixed(seconds < 36000 ? 1 : 0))
    }
    // Their numbers are read again twice a second while any is shown.
    property int extrasTick: 0
    Timer {
        objectName: "watchExtrasTimer"
        interval: 500
        repeat: true
        running: panel.visible && panel.extrasWidth > 0 && panel.plotTraces !== null
        onTriggered: ++panel.extrasTick
    }
    // rw shows while the deepest name keeps 7.2 body heights - or always, or
    // never, as the user chose in the header's menu (CO-1).
    readonly property bool accessByRoom: accessFull > 0 && deepestRoom(accessFull, statusFull, columnRules.typeBasis) >= Type.bodyPixels * 7.2
    readonly property real accessColumn: accessFull > 0 && shownBy("access", accessByRoom) ? Math.max(accessFull, userWidth("access")) : 0
    readonly property bool statusGlyph: statusFull > 0 && (userWidth("status") > 0 ? userWidth("status") < statusFull
                                                           : deepestRoom(accessColumn, statusFull, columnRules.typeBasis) < Type.bodyPixels * 7.2)
    readonly property real statusColumn: statusFull <= 0 || !shownBy("status", true) ? 0
        : userWidth("status") > 0 ? Math.max(glyphWidth, userWidth("status"))
        : statusGlyph ? glyphWidth : statusFull
    // The Name column's cap: the widest name and a gap, at least 24 body
    // heights, and a ceiling of 40 (about 75 characters, §1.2's line length):
    // only a path past the ceiling elides, by whole segments, so one long
    // path never puts every value far from its name (the review's 14.3,
    // which amends WL-9's "the cap never elides a name").
    // A width the user gave Name is its cap; Name still gives way first.
    readonly property real nameCap: userWidth("name") > 0 ? nameXAt(0) + Math.max(Type.nameFloor, userWidth("name"))
        : Math.max(Type.bodyPixels * 24, Math.min(nameSeen + columnGap, Type.bodyPixels * 40))
    // CO-1: the columns after Name, in the user's order, as wide as they are
    // now; the group starts where Value started before, and × follows it.
    readonly property real groupX: Math.max(nameXAt(0), Math.min(fillValueX(accessColumn, statusColumn, typeColumn, extrasWidth), nameCap + columnGap))
    readonly property var groupColumns: {
        const out = []
        const order = columnLayout.order
        for (let i = 0; i < order.length; ++i) {
            const id = order[i]
            const width = id === "value" ? valueColumn
                        : id === "type" ? typeColumn
                        : id === "access" ? accessColumn
                        : id === "status" ? statusColumn
                        : id !== "name" && id !== "remove" && extrasWidth > 0 && columnsShown.indexOf(id) >= 0 ? extraWidth(id) : 0
            if (width > 0)
                out.push({id: id, width: width})
        }
        return out
    }
    function xOf(id) {
        let x = groupX
        for (let i = 0; i < groupColumns.length; ++i) {
            if (groupColumns[i].id === id)
                return x
            x += groupColumns[i].width + columnGap
        }
        return -1
    }
    readonly property real valueX: xOf("value")
    readonly property real extrasX: groupX
    readonly property real typeX: xOf("type")
    readonly property real accessX: xOf("access")
    readonly property real statusX: xOf("status")
    // × follows the last shown column; the spare room of a wide dock lies after it.
    readonly property real removeX: {
        let x = groupX
        for (let i = 0; i < groupColumns.length; ++i)
            x += groupColumns[i].width + columnGap
        return x
    }
    // The column group's right edge: the last shown column's (Status, rw, Type, else Value).
    readonly property real groupRight: removeX - columnGap
    // Rows end left of the overlay scrollbar, so × never sits under it.
    readonly property real scrollReserve: Math.max(watchScrollBar.implicitWidth, Type.spacing) + Type.tight

    // The interval list: Continuous where the provider accepts 0, then the
    // usual steps; a stored value outside them is shown as it is; last,
    // Other…, which takes any interval in ms.
    readonly property int intervalMinimum: watch ? watch.intervalMinimum : 1
    readonly property int intervalMaximum: 60000
    readonly property var intervalSteps: [0, 100, 250, 500, 1000, 2000, 5000, 10000, 60000]
    readonly property var intervalChoices: {
        const value = pollInterval
        const steps = intervalSteps.filter(ms => ms >= intervalMinimum)
        if (steps.indexOf(value) < 0) {
            steps.push(value)
            steps.sort((a, b) => a - b)
        }
        return steps.map(ms => ({ ms: ms, text: intervalText(ms) }))
                    .concat([{ ms: -1, text: qsTr("Other…") }])
    }
    readonly property int intervalIndex: intervalChoices.findIndex(choice => choice.ms === pollInterval)
    function intervalText(ms) {
        if (ms === 0)
            return qsTr("Continuous")
        if (ms === 60000)
            return qsTr("1 min")
        if (ms >= 1000)
            return qsTr("%L1 s").arg(ms / 1000)
        return qsTr("%1 ms").arg(ms)
    }

    // No horizontal padding (WL-9 E1): row fills, stripes and the header rule
    // span the pane; text stands on one left line L (Type.padding) and the
    // toolbar ends on R (the scroll bar's edge).
    topPadding: Type.padding
    bottomPadding: Type.padding
    leftPadding: 0
    rightPadding: 0
    implicitWidth: Type.bodyPixels * 30
    background: Rectangle {
        color: panel.framed ? Theme.surface : Theme.surfaceWindow
        radius: panel.framed ? Type.radius * 2 : 0
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Type.tight

        RowLayout {
            id: bar
            objectName: "watchToolbar"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: panel.scrollReserve
            Layout.minimumHeight: Type.controlHeight
            spacing: panel.barGap
            // The title, which folds the list. One state, two ways in: a host
            // may set `expanded` and the title shows it; a click sets it.
            FoldTitle {
                id: fold
                objectName: "watchlistExpanded"
                visible: panel.collapsible
                text: qsTr("Watchlist")
                countText: qsTr("%L1").arg(panel.count)
                checked: panel.expanded
                onCheckedChanged: if (panel.expanded !== checked) panel.expanded = checked
            }
            Button {
                id: readOnce
                objectName: "refreshWatchButton"
                readonly property real barWidth: implicitContentWidth + leftPadding + rightPadding
                Layout.preferredWidth: barWidth
                Layout.preferredHeight: Type.controlHeight
                verticalPadding: 0
                visible: panel.readOnceInBar
                text: qsTr("Read once")
                enabled: panel.canRead
                onClicked: panel.requestStart(false)
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Read every watched Field once")
            }
            Button {
                id: start
                objectName: "startWatchButton"
                // As wide as the longer of its two words, so it does not jump.
                readonly property real barWidth: Math.max(startMetrics.advanceWidth, stopMetrics.advanceWidth)
                                                 + leftPadding + rightPadding
                TextMetrics { id: startMetrics; font: start.font; text: qsTr("Start") }
                TextMetrics { id: stopMetrics; font: start.font; text: qsTr("Stop") }
                Layout.preferredWidth: barWidth
                Layout.preferredHeight: Type.controlHeight
                verticalPadding: 0
                text: panel.active ? qsTr("Stop") : qsTr("Start")
                enabled: panel.active || (panel.connected && panel.count > 0 && panel.readable)
                onClicked: panel.active ? panel.requestStop() : panel.requestStart(true)
                Accessible.name: panel.active ? qsTr("Stop polling") : qsTr("Start polling")
            }
            Label {
                id: every
                objectName: "watchEvery"
                visible: panel.everyShown
                text: qsTr("Every")
                color: Theme.textMuted
                font.pointSize: Type.caption
            }
            // The interval's place: the list, or Other…'s field in its stead.
            // It says why while polling keeps it still, which a disabled list
            // under the pointer cannot.
            Item {
                id: intervalSlot
                Layout.preferredWidth: interval.barWidth
                Layout.preferredHeight: Type.controlHeight
                HoverHandler { id: intervalHover }
                ToolTip.visible: intervalHover.hovered && !interval.popup.visible
                ToolTip.delay: 700
                // Stopped after polling, the last cycle's time comes first: what
                // an interval can be chosen against.
                readonly property string lastCycle: !panel.paceKnown || panel.pace.polling !== true ? ""
                    : panel.pace.values === 1 ? qsTr("The last cycle of 1 value took %1.").arg(panel.durationText(panel.pace.lastCycleMs))
                    : qsTr("The last cycle of %L1 values took %2.").arg(panel.pace.values).arg(panel.durationText(panel.pace.lastCycleMs))
                readonly property string howOften: panel.pollInterval === 0
                    ? qsTr("Read again as soon as a read finishes, at low priority: other requests go first.")
                    : qsTr("How often to read. Fields are read one after another.")
                ToolTip.text: panel.active ? qsTr("Stop to change the interval.")
                            : intervalInput.visible ? qsTr("%L1 to %L2 ms, then Enter.").arg(panel.intervalMinimum).arg(panel.intervalMaximum)
                            : lastCycle.length > 0 ? lastCycle + " " + howOften
                            : howOften
                ComboBox {
                    id: interval
                    objectName: "watchInterval"
                    anchors.fill: parent
                    visible: !intervalInput.visible
                    model: panel.intervalChoices
                    textRole: "text"
                    implicitContentWidthPolicy: ComboBox.WidestText
                    readonly property real barWidth: implicitContentWidth + leftPadding + rightPadding
                    verticalPadding: 0
                    currentIndex: panel.intervalIndex
                    enabled: !panel.active && !!panel.watch
                    onActivated: index => {
                        const ms = panel.intervalChoices[index].ms
                        if (!panel.watch)
                            return
                        if (ms >= 0)
                            panel.watch.interval = ms
                        else
                            intervalInput.begin()
                    }
                    // Back to the provider's interval, whatever the list showed.
                    function resync() {
                        currentIndex = Qt.binding(() => panel.intervalIndex)
                    }
                    Accessible.name: qsTr("Polling interval")
                }
                // Other…: any interval, in milliseconds, in the list's place.
                // Enter sets it; Esc or a click elsewhere leaves it as it was.
                TextField {
                    id: intervalInput
                    objectName: "watchIntervalInput"
                    anchors.fill: parent
                    visible: false
                    topPadding: 0
                    bottomPadding: 0
                    rightPadding: unit.width + 2 * Type.spacing
                    validator: IntValidator { bottom: panel.intervalMinimum; top: panel.intervalMaximum }
                    inputMethodHints: Qt.ImhDigitsOnly
                    Accessible.name: qsTr("Polling interval in milliseconds")
                    Label {
                        id: unit
                        anchors.right: parent.right
                        anchors.rightMargin: Type.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("ms")
                        color: Theme.textMuted
                    }
                    function begin() {
                        text = String(panel.pollInterval)
                        visible = true
                        forceActiveFocus()
                        selectAll()
                    }
                    function finish() {
                        visible = false
                        interval.resync()
                        interval.forceActiveFocus()
                    }
                    onAccepted: {
                        if (panel.watch)
                            panel.watch.interval = Number(text)
                        finish()
                    }
                    Keys.onEscapePressed: finish()
                    onActiveFocusChanged: if (!activeFocus && visible) {
                        visible = false
                        // The panel is a focus scope: let go, or it would give
                        // the keys back to this hidden field.
                        focus = false
                        interval.resync()
                    }
                }
            }
            // The pace in the bar, a group's gap after the interval it
            // qualifies (WL-9 D1); behind, the warning glyph before it. The
            // same words, tooltip and announcements as under the bar.
            ToolIcon {
                objectName: "watchBarStatusGlyph"
                visible: panel.paceInBar && panel.statusWarns
                Layout.leftMargin: Type.groupSpacing - panel.barGap
                Layout.preferredWidth: panel.markSize
                Layout.preferredHeight: panel.markSize
                Layout.alignment: Qt.AlignVCenter
                name: "warning"
                color: Theme.warning
                Accessible.ignored: true
            }
            Label {
                id: barStatus
                // The name of whichever of the two places shows the status.
                objectName: panel.paceInBar ? "watchStatusLabel" : "watchBarStatusLabel"
                visible: panel.paceInBar
                Layout.leftMargin: panel.statusWarns ? 0 : Type.groupSpacing - panel.barGap
                Layout.alignment: Qt.AlignVCenter
                textFormat: Text.PlainText
                text: panel.statusText
                color: Theme.textSecondary
                font.pointSize: Type.caption
                readonly property string tip: panel.paceText.length > 0 ? panel.paceTip : ""
                Accessible.description: tip
                HoverHandler { id: barStatusHover }
                PlainToolTip {
                    objectName: panel.paceInBar ? "watchPaceTip" : "watchBarPaceTip"
                    visible: barStatusHover.hovered && barStatus.tip.length > 0
                    delay: 700
                    text: barStatus.tip
                }
            }
            Item {
                Layout.fillWidth: true
            }
            // List | Tree, as FileViewer's Values | Hex: checkable, the chosen
            // one filled; Left and Right move between them.
            Row {
                id: viewSegments
                objectName: "watchViewSegments"
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("View")
                visible: panel.viewInBar
                Layout.preferredHeight: Type.controlHeight
                spacing: 0
                ButtonGroup { id: viewModes }
                Repeater {
                    id: viewButtons
                    model: [
                        { tree: false, text: qsTr("List"), name: qsTr("List view"),
                          tip: qsTr("List: one row per path") },
                        { tree: true, text: qsTr("Tree"), name: qsTr("Tree view"),
                          tip: qsTr("Tree: grouped by path, as in the Device tree") }
                    ]
                    delegate: Button {
                        id: segment
                        required property var modelData
                        objectName: modelData.tree ? "watchViewTree" : "watchViewList"
                        // As wide as its word, whatever the style's minimum.
                        width: implicitContentWidth + leftPadding + rightPadding
                        height: Type.controlHeight
                        verticalPadding: 0
                        font.pointSize: Type.caption
                        text: modelData.text
                        checkable: true
                        checked: panel.treeView === modelData.tree
                        flat: !checked
                        ButtonGroup.group: viewModes
                        // One Tab stop a group, the checked one; a segment keeps
                        // its stop while it has the keys, since a choice made
                        // elsewhere (an arrow, Undo, a project) cannot take the
                        // stop from the item the keys are on.
                        focusPolicy: checked || activeFocus ? Qt.StrongFocus : Qt.ClickFocus
                        Accessible.role: Accessible.RadioButton
                        onClicked: panel.showTree(modelData.tree)
                        Keys.onLeftPressed: {
                            panel.showTree(false)
                            viewButtons.itemAt(0).forceActiveFocus(Qt.TabFocusReason)
                        }
                        Keys.onRightPressed: {
                            panel.showTree(true)
                            viewButtons.itemAt(1).forceActiveFocus(Qt.TabFocusReason)
                        }
                        Accessible.name: modelData.name
                        Accessible.description: modelData.tip
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 700
                        ToolTip.text: modelData.tip
                    }
                }
            }
            // Values shown in a form of their own, other than the Watchlist's
            // (WL-3c): how many, and a press shows every value as Original.
            // Before the format control in both its shapes; always in the row
            // and only clear when there is nothing to count, so its coming
            // and going moves nothing.
            Basic.ToolButton {
                id: ownFormats
                objectName: "watchOwnFormats"
                readonly property int rows: panel.ownFormatRows
                visible: panel.ownMarkShown
                opacity: rows > 0 ? 1 : 0
                // Held while it has the keys: a control the keys are on cannot
                // leave the Tab chain, so they go to the list first.
                enabled: rows > 0 || activeFocus
                onRowsChanged: if (rows === 0 && activeFocus) watchList.forceActiveFocus(Qt.TabFocusReason)
                Layout.leftMargin: panel.barGap
                Layout.preferredHeight: Type.controlHeight
                Layout.preferredWidth: implicitWidth
                FontMetrics { id: ownMetrics; font: ownFormats.font }
                // As wide as the most it can count, the Watchlist's rows.
                implicitWidth: {
                    void ownMetrics.font
                    return Math.ceil(ownMetrics.advanceWidth("\u25CF " + "9".repeat(String(Math.max(1, panel.count)).length)))
                           + leftPadding + rightPadding
                }
                padding: Type.tight
                focusPolicy: Qt.TabFocus
                font.pointSize: Type.caption
                text: "\u25CF " + rows.toLocaleString(Qt.locale(), "f", 0)
                contentItem: Text {
                    text: ownFormats.text
                    font: ownFormats.font
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: ownFormats.hovered ? Theme.textPrimary : Theme.textSecondary
                    Accessible.ignored: true
                }
                background: Rectangle {
                    radius: Type.radius
                    color: ownFormats.down ? Theme.statePressed : ownFormats.hovered ? Theme.stateHover : "transparent"
                    border.width: ownFormats.visualFocus ? 2 : 0
                    border.color: Theme.focusRing
                }
                onClicked: if (rows > 0) panel.resetFormats()
                readonly property string counted: rows === 1 ? qsTr("1 value shown in a format of its own")
                                                             : qsTr("%Ln values shown in a format of their own", "", rows)
                ToolTip.visible: rows > 0 && (hovered || visualFocus)
                ToolTip.delay: 700
                ToolTip.text: panel.format === "original"
                              ? qsTr("%1. Press to show every value as Original (Undo takes it back).").arg(counted)
                              : qsTr("%1. Press to show every value as Original, the Watchlist's format too (Undo takes it back).").arg(counted)
                Accessible.role: Accessible.Button
                Accessible.ignored: rows === 0
                Accessible.name: qsTr("Show every value as Original (%1)").arg(counted)
            }
            // Original | Dec | Hex, as List | Tree.
            Row {
                id: formatSegments
                objectName: "watchFormatSegments"
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Number format")
                visible: panel.formatInBar
                // A gap from List | Tree: two choices, not one of five.
                Layout.leftMargin: panel.barGap
                Layout.preferredHeight: Type.controlHeight
                spacing: 0
                ButtonGroup { id: formatModes }
                Repeater {
                    id: formatButtons
                    model: panel.formats
                    delegate: Button {
                        required property var modelData
                        required property int index
                        objectName: "watchFormat_" + modelData.name
                        width: implicitContentWidth + leftPadding + rightPadding
                        height: Type.controlHeight
                        verticalPadding: 0
                        font.pointSize: Type.caption
                        text: modelData.text
                        checkable: true
                        checked: panel.format === modelData.name
                        flat: !checked
                        ButtonGroup.group: formatModes
                        // One Tab stop a group, the checked one; a segment keeps
                        // its stop while it has the keys, since a choice made
                        // elsewhere (an arrow, Undo, a project) cannot take the
                        // stop from the item the keys are on.
                        focusPolicy: checked || activeFocus ? Qt.StrongFocus : Qt.ClickFocus
                        Accessible.role: Accessible.RadioButton
                        onClicked: panel.setFormat(modelData.name)
                        Keys.onLeftPressed: if (index > 0) {
                            panel.setFormat(panel.formats[index - 1].name)
                            formatButtons.itemAt(index - 1).forceActiveFocus(Qt.TabFocusReason)
                        }
                        Keys.onRightPressed: if (index < panel.formats.length - 1) {
                            panel.setFormat(panel.formats[index + 1].name)
                            formatButtons.itemAt(index + 1).forceActiveFocus(Qt.TabFocusReason)
                        }
                        Accessible.name: qsTr("%1 format").arg(modelData.text)
                        Accessible.description: modelData.tip
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 700
                        ToolTip.text: modelData.tip
                    }
                }
            }
            // Too narrow for three: one button showing the form, "Hex ▾", as
            // wide as its widest word.
            Button {
                id: formatButton
                objectName: "watchFormatButton"
                visible: panel.formatAvailable && !panel.formatInBar
                Layout.leftMargin: panel.barGap
                FontMetrics { id: formatMetrics; font: formatButton.font }
                implicitWidth: {
                    void formatMetrics.font
                    return Math.ceil(Math.max(...panel.formats.map(item => formatMetrics.advanceWidth(item.text + " ▾"))))
                           + leftPadding + rightPadding
                }
                Layout.preferredHeight: Type.controlHeight
                verticalPadding: 0
                flat: true
                font.pointSize: Type.caption
                text: panel.formatWord(panel.format) + " ▾"
                onClicked: formatMenu.popup(formatButton, 0, formatButton.height)
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: qsTr("Number format: %1").arg(panel.formatWord(panel.format))
                ToolTip.visible: hovered && !formatMenu.visible
                ToolTip.delay: 700
                ToolTip.text: qsTr("How the Watchlist shows its numbers")
                Menu {
                    id: formatMenu
                    objectName: "watchFormatMenu"
                    property bool differ: false
                    onAboutToShow: differ = panel.formatsDiffer()
                    ButtonGroup { id: formatItems; exclusive: true }
                    Repeater {
                        model: panel.formats
                        MenuItem {
                            required property var modelData
                            objectName: "watchFormatItem_" + modelData.name
                            text: modelData.text
                            checkable: true
                            checked: panel.format === modelData.name
                            ButtonGroup.group: formatItems
                            Accessible.description: modelData.tip
                            onTriggered: panel.setFormat(modelData.name)
                        }
                    }
                    MenuSeparator {
                        visible: panel.formatsResettable
                        height: visible ? implicitHeight : 0
                    }
                    MenuItem {
                        objectName: "watchFormatReset"
                        visible: panel.formatsResettable
                        height: visible ? implicitHeight : 0
                        enabled: visible && formatMenu.differ
                        leftPadding: panel.checkColumn(formatMenu.count > 0 ? formatMenu.itemAt(0) : null, horizontalPadding)
                        text: qsTr("Reset number formats to Original")
                        onTriggered: panel.resetFormats()
                    }
                }
            }
            Basic.ToolButton {
                id: more
                objectName: "watchMoreButton"
                implicitWidth: Type.controlHeight
                implicitHeight: Type.controlHeight
                padding: 0
                focusPolicy: Qt.TabFocus
                text: qsTr("More Watchlist actions")
                display: AbstractButton.IconOnly
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: dot
                        readonly property int dot: Math.max(2, Math.round(Type.bodyPixels * 0.2))
                        Repeater {
                            model: 3
                            Rectangle {
                                required property int index
                                width: parent.dot
                                height: parent.dot
                                radius: parent.dot / 2
                                color: more.enabled ? Theme.textPrimary : Theme.textDisabled
                            }
                        }
                    }
                }
                background: Rectangle {
                    radius: Type.radius
                    color: more.down || moreMenu.visible ? Theme.statePressed : more.hovered ? Theme.stateHover : "transparent"
                    border.width: more.visualFocus ? 2 : 0
                    border.color: Theme.focusRing
                }
                onClicked: moreMenu.popup(more, 0, more.height)
                ToolTip.visible: (hovered || visualFocus) && !moreMenu.visible
                ToolTip.delay: 700
                ToolTip.text: text
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: text
            }
        }

        // The second line of a bar too narrow for one (barWrapped): the
        // own-format mark and the format control, at the right end.
        RowLayout {
            id: barTail
            objectName: "watchToolbarTail"
            visible: panel.barWrapped
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: panel.scrollReserve
            Layout.minimumHeight: panel.barWrapped ? Type.controlHeight : 0
            spacing: panel.barGap
            Item {
                Layout.fillWidth: true
            }
        }

        Menu {
            id: moreMenu
            objectName: "watchMoreMenu"
            readonly property bool readManySupported: !!panel.watch && panel.watch.readManySupported
            readonly property bool explicitIndividual: !!panel.watch && panel.watch.requiresExplicitIndividual
            // Without ReadMany, and without a provider that wants the choice
            // made, Fields are read one by one and there is nothing to choose.
            readonly property bool choosable: readManySupported || explicitIndividual
            readonly property bool individual: !choosable || (!!panel.watch && panel.watch.individual)
            // Whether any value is shown other than as Original, as the menu opens.
            property bool formatsDiffer: false
            // A set compared with: its values not watched, and those that differ.
            property int setMissing: 0
            property int setDiffering: 0
            // Why the Batch cannot take those, in words.
            property string setRefusal: ""
            onAboutToShow: {
                formatsDiffer = panel.formatsDiffer()
                setMissing = panel.setName.length > 0 ? panel.watchSets.missing().length : 0
                setDiffering = panel.setName.length > 0 && panel.rows ? panel.setDifferences(panel.rows.allSourceRows()).length : 0
                setRefusal = setDiffering > 0 && panel.setBatch ? panel.watchSets.savedRefusal(panel.rows.allSourceRows()) : ""
            }
            // As wide as its widest item, whatever the style's own width; the
            // plain items keep the check column, so every label lines up.
            readonly property real widestItem: {
                let widest = 0
                for (let i = 0; i < count; ++i) {
                    const item = itemAt(i)
                    if (item && item.height > 0)
                        widest = Math.max(widest, item.implicitWidth)
                }
                return widest
            }
            width: Math.max(implicitWidth, widestItem + leftPadding + rightPadding)
            // A style that draws the check inside the item's left padding has
            // kept the column there already (TelemetryDark); one that draws it
            // at the padding's edge pushes the label past it (Basic).
            readonly property real checkColumn: readManyItem.leftPadding
                + (readManyItem.indicator && readManyItem.indicator.x >= readManyItem.leftPadding
                   ? readManyItem.indicator.width + readManyItem.spacing : 0)
            MenuItem {
                objectName: "refreshWatchItem"
                visible: !panel.readOnceInBar
                height: panel.readOnceInBar ? 0 : implicitHeight
                leftPadding: moreMenu.checkColumn
                text: qsTr("Read once")
                // Off while hidden: the menu's arrows do not skip a hidden item.
                enabled: panel.canRead && !panel.readOnceInBar
                onTriggered: panel.requestStart(false)
            }
            MenuItem {
                objectName: "addWatchItem"
                leftPadding: moreMenu.checkColumn
                text: qsTr("Watch the selected Field")
                enabled: !!panel.watch && panel.watch.canAdd && !panel.changeLocked
                onTriggered: {
                    // Through the property: setting the title's state would
                    // break its binding to `expanded`.
                    if (panel.watch.addSelection())
                        panel.expanded = true
                }
            }
            // Read and Watch, then how the rows are shown.
            MenuSeparator {
                visible: panel.formatsResettable || (panel.treeAvailable && !panel.viewInBar)
                         || (panel.sortable && !panel.treeView)
                height: visible ? implicitHeight : 0
            }
            MenuItem {
                objectName: "watchViewListItem"
                readonly property bool shown: panel.treeAvailable && !panel.viewInBar
                visible: shown
                height: shown ? implicitHeight : 0
                enabled: shown
                checkable: true
                ButtonGroup.group: viewItems
                checked: !panel.treeView
                text: qsTr("List view")
                onTriggered: panel.showTree(false)
            }
            MenuItem {
                objectName: "watchViewTreeItem"
                readonly property bool shown: panel.treeAvailable && !panel.viewInBar
                visible: shown
                height: shown ? implicitHeight : 0
                enabled: shown
                checkable: true
                ButtonGroup.group: viewItems
                checked: panel.treeView
                text: qsTr("Tree view")
                onTriggered: panel.showTree(true)
            }
            MenuItem {
                objectName: "watchExpandAll"
                visible: panel.treeView
                height: panel.treeView ? implicitHeight : 0
                enabled: panel.treeView && panel.rows.count > 0
                leftPadding: moreMenu.checkColumn
                text: qsTr("Expand all")
                onTriggered: panel.rows.expandAll()
            }
            MenuItem {
                objectName: "watchCollapseAll"
                visible: panel.treeView
                height: panel.treeView ? implicitHeight : 0
                enabled: panel.treeView && panel.rows.count > 0
                leftPadding: moreMenu.checkColumn
                text: qsTr("Collapse all")
                onTriggered: panel.rows.collapseAll()
            }
            MenuItem {
                objectName: "watchSortByName"
                readonly property bool shown: panel.sortable && !panel.treeView
                visible: shown
                height: shown ? implicitHeight : 0
                enabled: shown
                checkable: true
                checked: panel.sorted
                text: qsTr("Sort by name")
                onTriggered: panel.setSorted(!panel.sorted)
            }
            // S4-H: the optional columns after Value.
            Menu {
                id: columnsMenu
                objectName: "watchColumnsMenu"
                enabled: panel.rows !== null && panel.rows.columns !== undefined
                title: panel.extrasHidden ? qsTr("Columns (no room)") : qsTr("Columns")
                Repeater {
                    model: [{name: "minimum", text: qsTr("Min")}, {name: "maximum", text: qsTr("Max")},
                            {name: "mean", text: qsTr("Mean")}, {name: "age", text: qsTr("Age")},
                            {name: "range", text: qsTr("Range")}, {name: "default", text: qsTr("Default")}]
                    MenuItem {
                        required property var modelData
                        objectName: "watchColumnItem_" + modelData.name
                        checkable: true
                        checked: panel.columnsChosen.indexOf(modelData.name) >= 0
                        text: modelData.text
                        onTriggered: panel.setColumn(modelData.name, !panel.columnsChosen.includes(modelData.name))
                    }
                }
            }
            MenuItem {
                objectName: "watchCopyTable"
                leftPadding: moreMenu.checkColumn
                enabled: panel.count > 0 && panel.rows !== null && typeof panel.rows.allSourceRows === "function"
                text: qsTr("Copy the Watchlist as a table")
                onTriggered: panel.copyTable(panel.rows.allSourceRows())
            }
            // S6: a parameter set.
            MenuSeparator {
                visible: panel.setAvailable
                height: visible ? implicitHeight : 0
            }
            MenuItem {
                objectName: "watchSetSave"
                visible: panel.setAvailable
                height: visible ? implicitHeight : 0
                leftPadding: moreMenu.checkColumn
                enabled: visible && panel.count > 0
                text: panel.selectedCount >= 2 ? qsTr("Save %Ln values as a parameter set\u2026", "", panel.selectedCount)
                                               : qsTr("Save values as a parameter set\u2026")
                onTriggered: setSaveDialog.open()
            }
            MenuItem {
                objectName: "watchSetCompare"
                visible: panel.setAvailable
                height: visible ? implicitHeight : 0
                leftPadding: moreMenu.checkColumn
                text: qsTr("Compare with a parameter set\u2026")
                onTriggered: setOpenDialog.open()
            }
            MenuItem {
                objectName: "watchSetMissing"
                visible: panel.setName.length > 0 && moreMenu.setMissing > 0
                height: visible ? implicitHeight : 0
                leftPadding: moreMenu.checkColumn
                enabled: visible && !panel.changeLocked
                text: qsTr("Watch the set's %Ln values not watched", "", moreMenu.setMissing)
                onTriggered: panel.watchMissing()
            }
            MenuItem {
                objectName: "watchSetBatch"
                visible: panel.setName.length > 0 && panel.setBatch
                height: visible ? implicitHeight : 0
                leftPadding: moreMenu.checkColumn
                enabled: visible && moreMenu.setDiffering > 0 && moreMenu.setRefusal.length === 0
                text: qsTr("Add the %Ln saved values that differ to the Batch", "", moreMenu.setDiffering)
                      + (moreMenu.setRefusal.length > 0 ? "\t" + qsTr("a struct is written whole") : "")
                Accessible.description: moreMenu.setRefusal
                onTriggered: panel.batchDifferences(panel.rows.allSourceRows())
            }
            MenuItem {
                objectName: "watchSetStop"
                visible: panel.setName.length > 0
                height: visible ? implicitHeight : 0
                leftPadding: moreMenu.checkColumn
                text: qsTr("Stop comparing with %1").arg(panel.setName)
                onTriggered: {
                    const name = panel.setName
                    panel.watchSets.clear()
                    panel.say(qsTr("No longer comparing with %1").arg(name), 0)
                }
            }
            MenuItem {
                objectName: "watchResetFormats"
                visible: panel.formatsResettable
                height: panel.formatsResettable ? implicitHeight : 0
                enabled: panel.formatsResettable && moreMenu.formatsDiffer
                leftPadding: moreMenu.checkColumn
                text: qsTr("Reset number formats to Original")
                onTriggered: panel.resetFormats()
            }
            MenuSeparator {}
            MenuItem {
                id: readManyItem
                objectName: "watchModeReadMany"
                visible: moreMenu.choosable
                height: moreMenu.choosable ? implicitHeight : 0
                ButtonGroup.group: modes
                checkable: true
                checked: !moreMenu.individual
                enabled: moreMenu.choosable && !panel.active
                text: moreMenu.readManySupported ? qsTr("Read with ReadMany") : qsTr("Read with ReadMany (unavailable)")
                onTriggered: panel.watch.individual = false
            }
            MenuItem {
                objectName: "watchModeFieldRead"
                ButtonGroup.group: modes
                checkable: true
                checked: moreMenu.individual
                enabled: moreMenu.choosable && !panel.active
                text: qsTr("Read each Field with FieldRead")
                onTriggered: panel.watch.individual = true
            }
            // Pushes (SUB-1): the device sends what it can instead of being polled.
            MenuItem {
                objectName: "watchPushAllowed"
                checkable: true
                checked: !!panel.watch && panel.watch.pushAllowed
                enabled: !!panel.watch && panel.watch.pushOffered
                // Off on a device that does not push; the label stays short, so
                // the menu keeps its width on a narrow window.
                text: qsTr("Let the device push values")
                onTriggered: panel.watch.pushAllowed = checked
            }
            MenuSeparator {}
            MenuItem {
                objectName: "clearWatchItem"
                leftPadding: moreMenu.checkColumn
                text: qsTr("Clear the Watchlist")
                enabled: panel.count > 0 && !panel.changeLocked
                onTriggered: panel.clearAll()
            }
        }

        // The status under the toolbar, wrapped: the pace when the bar cannot
        // hold it whole beside every other control (WL-9 D1), a wait, a
        // failure's advice read whole however long; the toolbar does not move
        // as it changes. Behind its interval, the warning glyph precedes it.
        RowLayout {
            id: statusRow
            objectName: "watchStatusRow"
            visible: panel.statusLineShown && !panel.paceInBar
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: panel.scrollReserve
            spacing: Type.spacing
            ToolIcon {
                objectName: "watchStatusGlyph"
                visible: panel.statusWarns
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (statusLineMetrics.height - height) / 2)
                Layout.preferredWidth: panel.markSize
                Layout.preferredHeight: panel.markSize
                name: "warning"
                color: Theme.warning
                Accessible.ignored: true
            }
            Label {
                id: statusLine
                objectName: panel.paceInBar ? "watchLineStatusLabel" : "watchStatusLabel"
                Layout.fillWidth: true
                // The height its text takes, wrapped: the layout missed this
                // label's implicit height growing (a bigger font, a glyph from a
                // fallback font) and cut the last line.
                Layout.preferredHeight: Math.ceil(contentHeight)
                textFormat: Text.PlainText
                text: panel.statusText
                color: panel.readManyAdvice ? Theme.warning : Theme.textSecondary
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
                readonly property string tip: panel.paceText.length > 0 ? panel.paceTip : ""
                Accessible.description: tip
                FontMetrics { id: statusLineMetrics; font: statusLine.font }
                HoverHandler { id: statusHover }
                PlainToolTip {
                    objectName: panel.paceInBar ? "watchLinePaceTip" : "watchPaceTip"
                    visible: statusHover.hovered && statusLine.tip.length > 0
                    delay: 700
                    text: statusLine.tip
                }
            }
        }
        // What was done last, in one line (WL-9 D1): a row's write ("Wrote
        // 22:31:05 · device.Config.Gain = 2 · read back 2"), why a row can't be
        // written, or what the panel did ("Removed 3 values of device.Config ·
        // Undo"). The newer event wins. A failure has the error glyph, a doubt
        // the warning glyph, its words in the primary colour; a confirmed
        // write's time flashes once. What a newer event pushes out, the row
        // still shows.
        RowLayout {
            id: writeLine
            objectName: "watchWriteLine"
            visible: panel.open && panel.lastEvent === "write" && writeOutcome.text.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: panel.scrollReserve
            spacing: Type.spacing
            ErrorGlyph {
                objectName: "watchWriteGlyph"
                visible: writeOutcome.kind === "refused"
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (writeOutcome.lineHeightPixels - height) / 2)
            }
            ToolIcon {
                objectName: "watchWriteWarning"
                visible: writeOutcome.kind === "differs" || writeOutcome.kind === "unconfirmed"
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (writeOutcome.lineHeightPixels - height) / 2)
                Layout.preferredWidth: panel.markSize
                Layout.preferredHeight: panel.markSize
                name: "warning"
                color: Theme.warning
                Accessible.ignored: true
            }
            Label {
                id: writeOutcome
                objectName: "watchWriteOutcome"
                Layout.fillWidth: true
                // Its two lines at most from its implicit height: a height set
                // from the text it shows would cut it to the first line.
                Layout.minimumWidth: 0
                readonly property real lineHeightPixels: writeMetrics.height
                textFormat: Text.PlainText
                text: panel.writeLineText
                readonly property string kind: panel.writeRefusalText.length > 0 ? "refused" : panel.writeKind
                readonly property bool failed: kind === "refused" || kind === "differs" || kind === "unconfirmed"
                color: failed ? Theme.textPrimary : Theme.textSecondary
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                Accessible.name: text
                FontMetrics { id: writeMetrics; font: writeOutcome.font }
                HoverHandler { id: writeHover }
                PlainToolTip { visible: writeHover.hovered && writeOutcome.truncated; text: writeOutcome.text; delay: 700 }
                // The time, flashed once in the accent when a write is read back
                // as written: the same glyphs over the line's own, fading out.
                Label {
                    id: writeTime
                    objectName: "watchWriteTime"
                    readonly property var found: /\b\d{1,2}:\d{2}:\d{2}\b/.exec(writeOutcome.text)
                    text: found ? found[0] : ""
                    x: found ? Math.round(writePrefix.advanceWidth) : 0
                    y: 0
                    height: writeOutcome.lineHeightPixels
                    textFormat: Text.PlainText
                    font: writeOutcome.font
                    color: Theme.accent
                    opacity: 0
                    visible: text.length > 0 && writePrefix.advanceWidth < writeOutcome.width
                    Accessible.ignored: true
                    TextMetrics {
                        id: writePrefix
                        font: writeOutcome.font
                        text: writeTime.found ? writeOutcome.text.substring(0, writeTime.found.index) : ""
                    }
                }
                OpacityAnimator {
                    id: writeTimeFlash
                    target: writeTime
                    from: 1
                    to: 0
                    duration: Motion.flash
                    easing.type: Easing.InQuad
                }
            }
            LinkButton {
                objectName: "watchAllowChanges"
                visible: panel.writeRefusalText.length > 0 && panel.writeRefusalChanges &&
                         !!panel.watch && !panel.watch.allowMutations
                Layout.alignment: Qt.AlignTop
                font.pointSize: Type.caption
                text: qsTr("Allow changes")
                onClicked: {
                    panel.watch.allowMutations = true
                    panel.writeRefusalText = ""
                    panel.writeRefusalChanges = false
                }
            }
        }
        // Qt Quick has no clipboard API; a hidden editor copies its text.
        TextEdit { id: clipboardHelper; visible: false; textFormat: TextEdit.PlainText }
        // What the last removal, copy or format did, as the Device tree says
        // it: "Removed 3 values of device.Config · Undo", Undo while that step
        // is the one Undo would take; "Copied device.Config.Gain". It speaks
        // for the Watchlist's steps undone or redone anywhere. The same line
        // as a write's outcome: whichever came last shows.
        UndoNotice {
            id: notice
            objectName: "watchNotice"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: panel.scrollReserve
            active: panel.open
            visible: active && text.length > 0 && panel.lastEvent !== "write"
            history: panel.history
            kinds: ["watch.rows", "watch.format"]
            revision: panel.revision
            onMessageChanged: if (message.length > 0) panel.lastEvent = "notice"
        }
        // Column titles over the rows, each at its column's x on every row;
        // "Name" over the depth-0 names. They stay while the rows scroll, a
        // group's gap below the lines above them (WL-9 E2).
        Item {
            id: columnTitles
            objectName: "watchColumns"
            z: 1 // the resize guide lies over the rows
            visible: panel.open && panel.count > 0
            Layout.fillWidth: true
            Layout.topMargin: Type.groupSpacing - Type.tight
            Layout.preferredHeight: nameHeader.implicitHeight
            // The list by name, A-Z, and back to the order added (WL-2c); the
            // tree keeps the device's order, so its header only names.
            Label {
                id: nameHeader
                objectName: "watchColumnName"
                readonly property bool sortable: panel.sortable && !panel.treeView
                text: sortable && panel.sorted ? qsTr("Name") + " ▴" : qsTr("Name")
                color: nameHeaderHover.hovered && sortable ? Theme.textPrimary : Theme.textSecondary
                font.pointSize: Type.caption
                // A target as tall as a row; the text stays on the names' x.
                leftPadding: Type.tight
                rightPadding: Type.tight
                topPadding: Type.tight
                bottomPadding: Type.tight
                x: panel.nameXAt(0) - leftPadding
                width: Math.min(implicitWidth, Math.max(0, panel.valueX - panel.columnGap - x))
                elide: Text.ElideRight
                background: Rectangle {
                    radius: Type.radius
                    color: nameHeaderTap.pressed ? Theme.statePressed
                         : nameHeaderHover.hovered && nameHeader.sortable ? Theme.stateHover : "transparent"
                }
                HoverHandler { id: nameHeaderHover; enabled: nameHeader.sortable }
                TapHandler {
                    id: nameHeaderTap
                    enabled: nameHeader.sortable
                    onTapped: panel.setSorted(!panel.sorted)
                }
                PlainToolTip {
                    visible: nameHeaderHover.hovered && nameHeader.sortable
                    delay: 700
                    text: panel.sorted ? qsTr("Sorted by name, A-Z · click for the order added")
                                       : qsTr("Sort by name, A-Z")
                }
                Accessible.role: Accessible.ColumnHeader
                Accessible.name: sortable && panel.sorted ? qsTr("Name, sorted A to Z") : qsTr("Name")
                Accessible.description: sortable ? (panel.sorted ? qsTr("Press for the order added") : qsTr("Press to sort by name, A to Z")) : ""
                Accessible.onPressAction: if (sortable) panel.setSorted(!panel.sorted)
            }
            ColumnTitle {
                objectName: "watchColumnValue"
                x: panel.valueX
                width: panel.valueColumn
                text: qsTr("Value")
                horizontalAlignment: Text.AlignRight
            }
            Repeater {
                model: panel.extrasWidth > 0 ? panel.columnsShown : []
                ColumnTitle {
                    id: extraTitle
                    required property string modelData
                    objectName: "watchColumn_" + modelData
                    x: panel.extrasX + panel.extraOffset(modelData)
                    width: panel.extraWidth(modelData)
                    horizontalAlignment: Text.AlignRight
                    text: modelData === "saved" ? qsTr("Saved") : modelData === "minimum" ? qsTr("Min") : modelData === "maximum" ? qsTr("Max")
                        : modelData === "mean" ? qsTr("Mean") : modelData === "range" ? qsTr("Range")
                        : modelData === "default" ? qsTr("Default") : qsTr("Age")
                    readonly property string words: modelData === "saved" ? qsTr("The value in %1").arg(panel.setName)
                        : modelData === "range" ? qsTr("The values the device accepts, as it declares them")
                        : modelData === "default" ? qsTr("The value the device declares as its default")
                        : modelData === "minimum" ? qsTr("The smallest reading of the last 10 minutes")
                        : modelData === "maximum" ? qsTr("The largest reading of the last 10 minutes")
                        : modelData === "mean" ? qsTr("The mean of the readings of the last 10 minutes")
                        : qsTr("The time since the last reading")
                    Accessible.name: modelData === "minimum" ? qsTr("Minimum") : modelData === "maximum" ? qsTr("Maximum") : text
                    Accessible.description: words
                    HoverHandler { id: extraTitleHover }
                    PlainToolTip {
                        visible: extraTitleHover.hovered
                        delay: 700
                        text: extraTitle.words
                    }
                }
            }
            ColumnTitle {
                objectName: "watchColumnType"
                visible: panel.typeColumn > 0
                x: panel.typeX
                width: panel.typeColumn
                text: qsTr("Type")
                Accessible.description: panel.typeScopesCut ? watchTypeTitleTip.text : ""
                HoverHandler { id: watchTypeTitleHover }
                PlainToolTip {
                    id: watchTypeTitleTip
                    objectName: "watchTypeHeaderToolTip"
                    visible: watchTypeTitleHover.hovered && panel.typeScopesCut
                    text: qsTr("Scopes are hidden for room; hover a type for its full name.")
                    delay: 700
                }
            }
            ColumnTitle {
                objectName: "watchColumnAccess"
                visible: panel.accessColumn > 0
                x: panel.accessX
                width: panel.accessColumn
                text: qsTr("rw")
                Accessible.name: qsTr("Access")
                ToolTip.visible: accessTitleHover.hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Access: r can be read, w can be written")
                HoverHandler { id: accessTitleHover }
            }
            ColumnTitle {
                objectName: "watchColumnStatus"
                visible: panel.statusColumn > 0
                x: panel.statusX
                width: panel.statusColumn
                text: panel.statusGlyph ? "" : qsTr("Status")
            }
            // CO-1: drag a gap to size a column, a title to move it,
            // right-click for the columns; one Tab stop for the keys.
            ColumnHeader {
                id: columnHeader
                objectName: "watchColumnHeader"
                anchors.fill: parent
                layout: columnLayout
                cells: panel.columnCells
                gap: panel.columnGap
                spare: Math.max(0, panel.listWidth - panel.removeX - panel.removeColumnWidth)
                guideHeight: watchList.height
                automatic: ({access: panel.accessByRoom, status: true})
                extraItems: panel.rows !== null && panel.rows.columns !== undefined ? [
                    {id: "minimum", title: qsTr("Min"), shown: panel.columnsChosen.indexOf("minimum") >= 0},
                    {id: "maximum", title: qsTr("Max"), shown: panel.columnsChosen.indexOf("maximum") >= 0},
                    {id: "mean", title: qsTr("Mean"), shown: panel.columnsChosen.indexOf("mean") >= 0},
                    {id: "age", title: qsTr("Age"), shown: panel.columnsChosen.indexOf("age") >= 0},
                    {id: "range", title: qsTr("Range"), shown: panel.columnsChosen.indexOf("range") >= 0},
                    {id: "default", title: qsTr("Default"), shown: panel.columnsChosen.indexOf("default") >= 0}
                ] : []
                onExtraToggled: function(id) { panel.setColumn(id, !panel.columnsChosen.includes(id)) }
                onActivated: function(id) { if (id === "name" && nameHeader.sortable) panel.setSorted(!panel.sorted) }
                onLeave: watchList.forceActiveFocus()
            }
        }
        // The rule under the titles spans the pane, as the row fills do.
        Rectangle {
            objectName: "watchColumnsRule"
            visible: panel.open && panel.count > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.outlineVariant
        }

        // Folded, the list keeps its place at no height rather than hiding:
        // hidden, then shown with its model in the same change, this panel made
        // its rows twice and a held row was destroyed (Qt 6.12, the inspector's
        // check; not reproduced in a smaller case).
        ListView {
            id: watchList
            Accessible.role: panel.treeView ? Accessible.Tree : Accessible.List
            onCurrentIndexChanged: {
                guideTimer.restart()
                if (panel.writeRefusalLeft)
                    return
                panel.writeRefusalText = ""
                panel.writeRefusalChanges = false
            }
            objectName: "watchlistView"
            Accessible.name: qsTr("Watchlist")
            Layout.fillWidth: true
            // A mouse drag takes rows onto the Plot or elsewhere (LP-1g3), as
            // in a file manager; the wheel, a touchpad and the scroll bar
            // scroll, and a touch screen still flicks.
            acceptedButtons: Qt.NoButton
            // With the "+" row the list is as tall as its rows, the row right
            // under the last one; past the room it scrolls. It fills, up to its
            // rows: a layout keeps an item that does not fill at its preferred
            // height, so a list as tall as many rows would never shrink to the
            // room and never scroll.
            Layout.fillHeight: panel.open
            Layout.preferredHeight: !panel.open ? 0 : panel.addAvailable ? Math.max(1, contentHeight)
                                                                     : Math.max(120, Type.rowHeight * 5)
            Layout.maximumHeight: panel.open && panel.addAvailable ? Math.max(1, contentHeight) : Number.POSITIVE_INFINITY
            Layout.minimumHeight: panel.open && panel.addAvailable ? Math.min(contentHeight, Type.rowHeight * 3) : 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // Rows are made as they come into view, at once. With the default
            // cache buffer the rows past the edge were made in the background,
            // and a row still being made when the rows changed was dropped half
            // made: Qt 6.12 warned "DelegateModel::cancel: index out range" when
            // the list emptied, or kept counting the row's controls as being
            // created until the engine closed. The client's emulated-device
            // check failed 21 runs in 60 that way.
            cacheBuffer: 0
            // Rows a drop or the "+" row adds settle in as one block (DD-1):
            // up 4 px and in, on the render thread; at once with reduced motion.
            add: Transition {
                objectName: "watchlistSettle"
                enabled: !panel.reducedMotion
                ParallelAnimation {
                    OpacityAnimator { from: 0; to: 1; duration: Motion.settle; easing.type: Easing.OutCubic }
                    YAnimator {
                        from: ViewTransition.destination.y + 4
                        to: ViewTransition.destination.y
                        duration: Motion.settle
                        easing.type: Easing.OutCubic
                    }
                }
            }
            model: !panel.open ? null : panel.rows ? panel.rows : panel.watch ? panel.watch.rows : null
            // The keyboard: arrows move the current row, Delete removes it,
            // F2 or Enter writes a writable one.
            activeFocusOnTab: panel.open
            // Every key that moves is the list's own (Keys.onPressed), so the
            // selection follows; none moves while a row is edited.
            keyNavigationEnabled: false
            currentIndex: -1
            // In: the cursor on the first selected row, the selection kept;
            // with none, the first row.
            onActiveFocusChanged: {
                if (!activeFocus || currentIndex >= 0 || count === 0)
                    return
                const selected = panel.selectable ? panel.rows.selectedRows() : []
                if (selected.length > 0)
                    currentIndex = selected[0]
                else
                    panel.moveTo(0, "select")
            }
            // Copies are the list's own while it has the keys; Ctrl+Z is the
            // whole panel's.
            Keys.onShortcutOverride: event => {
                if (event.key === Qt.Key_C && currentIndex >= 0 && (event.modifiers === Qt.ControlModifier
                        || event.modifiers === (Qt.AltModifier | Qt.ShiftModifier)
                        || event.modifiers === (Qt.ControlModifier | Qt.ShiftModifier)))
                    event.accepted = true
                if (event.key === Qt.Key_A && event.modifiers === Qt.ControlModifier && panel.selectable
                        && !(currentItem && currentItem.editing))
                    event.accepted = true
                if (event.key === Qt.Key_P && event.modifiers === Qt.ControlModifier && currentIndex >= 0 && panel.plotTraces)
                    event.accepted = true
                if (event.key === Qt.Key_B && event.modifiers === Qt.ControlModifier && currentIndex >= 0 && panel.batchAvailable)
                    event.accepted = true
            }
            Keys.onPressed: event => {
                // Insert from anywhere in the list, or Down past the last row: the "+" row.
                const editing = currentItem !== null && currentItem.editing === true
                if (panel.addAvailable && !editing && (event.key === Qt.Key_Insert
                        || (event.key === Qt.Key_Down && event.modifiers === Qt.NoModifier && currentIndex === count - 1))) {
                    addRow.begin()
                    event.accepted = true
                    return
                }
                // While a row is edited its keys are the editor's alone.
                if (editing)
                    return
                // Alt+Enter: the value's properties, what its device declares (VL-3g).
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.AltModifier)
                        && currentItem !== null && currentItem.isGroup !== true) {
                    event.accepted = panel.showProperties(currentItem)
                    return
                }
                // Moving selects; Shift extends from the anchor, Ctrl moves
                // the cursor alone.
                if (count > 0) {
                    const shift = (event.modifiers & Qt.ShiftModifier) !== 0
                    const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                    const how = shift ? "extend" : ctrl ? "cursor" : "select"
                    const page = Math.max(1, Math.floor(height / Type.rowHeight) - 1)
                    const at = Math.max(0, currentIndex)
                    let to = -1
                    if (event.key === Qt.Key_Up)
                        to = currentIndex < 0 ? 0 : Math.max(0, at - 1)
                    else if (event.key === Qt.Key_Down)
                        to = currentIndex < 0 ? 0 : Math.min(count - 1, at + 1)
                    else if (event.key === Qt.Key_Home)
                        to = 0
                    else if (event.key === Qt.Key_End)
                        to = count - 1
                    else if (event.key === Qt.Key_PageUp)
                        to = Math.max(0, at - page)
                    else if (event.key === Qt.Key_PageDown)
                        to = Math.min(count - 1, at + page)
                    if (to >= 0 && (event.modifiers & ~(Qt.ShiftModifier | Qt.ControlModifier | Qt.KeypadModifier)) === 0) {
                        panel.moveTo(to, how)
                        event.accepted = true
                        return
                    }
                    if (panel.selectable && event.key === Qt.Key_A && event.modifiers === Qt.ControlModifier) {
                        panel.rows.selectAll()
                        panel.selectionGesture()
                        event.accepted = true
                        return
                    }
                    if (panel.selectable && currentIndex >= 0 && event.key === Qt.Key_Space
                            && event.modifiers === Qt.ControlModifier) {
                        panel.rows.select(currentIndex, true)
                        panel.selectionGesture()
                        event.accepted = true
                        return
                    }
                    if (panel.selectable && currentIndex >= 0 && event.key === Qt.Key_Escape
                            && event.modifiers === Qt.NoModifier
                            && (panel.selectedCount > 1 || !panel.rows.isSelected(currentIndex))) {
                        panel.rows.select(currentIndex)
                        panel.selectionGesture()
                        event.accepted = true
                        return
                    }
                }
                if (currentIndex < 0)
                    return
                // Esc steps out: after the selection, a held text or a
                // doubtful write's mark on the current row goes (WL-9 C2).
                if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
                    event.accepted = panel.dropRowHeld(currentItem)
                    return
                }
                if (event.key === Qt.Key_C && event.modifiers === Qt.ControlModifier) {
                    event.accepted = panel.copyRows(currentIndex, "lines")
                    return
                }
                if (event.key === Qt.Key_C && event.modifiers === (Qt.AltModifier | Qt.ShiftModifier)) {
                    event.accepted = panel.copyRows(currentIndex, "paths")
                    return
                }
                if (event.key === Qt.Key_C && event.modifiers === (Qt.ControlModifier | Qt.ShiftModifier)) {
                    event.accepted = panel.copyTable(panel.sourcesAt(currentIndex))
                    return
                }
                // On the live Plot, or off it: the selection, a node's values.
                if (event.key === Qt.Key_P && event.modifiers === Qt.ControlModifier) {
                    event.accepted = panel.togglePlot(currentIndex)
                    return
                }
                // Into the Batch: the selection, a node's values (16.4).
                if (event.key === Qt.Key_B && event.modifiers === Qt.ControlModifier && panel.batchAvailable) {
                    panel.batchRows(currentIndex)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
                    if (currentItem)
                        panel.openRowMenu(currentIndex, currentItem, Type.padding, currentItem.height)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Delete && !panel.changeLocked) {
                    panel.removeAt(currentIndex)
                    event.accepted = true
                // The keys every tree shares (TreeKeys.js), as in the Device
                // tree: Right opens, then steps in, Left folds, then steps
                // out; "*" and "-" open and fold everything under the row;
                // Enter folds a branch. The list's own handler above has
                // Home, End, the Menu key and Ctrl+C already, with the
                // selection.
                } else if (panel.treeView && currentItem && TreeKeys.handle(event, panel.treeAdapter())) {
                    event.accepted = true
                } else if ((event.key === Qt.Key_F2 || event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                           && currentItem && currentItem.writable) {
                    currentItem.startEdit()
                    event.accepted = true
                } else if (event.key === Qt.Key_F2 && currentItem && currentItem.isValue) {
                    panel.sayNotWritable(currentItem)
                    event.accepted = true
                }
            }
            ScrollBar.vertical: ScrollBar {
                id: watchScrollBar
                objectName: "watchlistScrollBar"
                policy: ScrollBar.AsNeeded
            }
            // A focus scope: the list gives its current row the focus again
            // when rows come in above it, and the row hands it to its open
            // editor instead of taking it away.
            delegate: FocusScope {
                id: watchRow
                objectName: "watchlistRow"
                required property int index
                required property string name
                required property string status
                required property string text
                // Optional roles (writable, sampleValue, sampleExact, the WL-9
                // ones) are read through the model object, so other providers
                // need not have them.
                required property var model
                width: watchList.width
                // Dragged by the mouse past the threshold: its values' paths go
                // with it, to whatever accepts them.
                property var dragged: []
                Drag.dragType: Drag.Automatic
                Drag.supportedActions: Qt.CopyAction
                Drag.active: rowDrag.active
                Drag.mimeData: ({"application/x-telemetry-paths": JSON.stringify({from: "watchlist", paths: watchRow.dragged}),
                                "text/plain": watchRow.dragged.join("\n")})
                DragHandler {
                    id: rowDrag
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    // Only from a press on the row itself: a window's button over it keeps
                    // its own. The panel is a Pane, which takes every press on it, so the
                    // drag has to be able to take it over. Declared before pressPoint, so
                    // asked after it at the press; as the Device tree's rows.
                    enabled: pressPoint.active && !watchRow.editing
                }
                // The paths are taken at the press, before the drag starts.
                PointHandler {
                    id: pressPoint
                    acceptedButtons: Qt.LeftButton
                    onActiveChanged: if (active) watchRow.dragged = panel.dragPaths(watchRow.index)
                }
                // A writable Field is changed in its own row, as in Live
                // Expressions: double-click the value (or F2), Enter writes,
                // Esc cancels; Tab or a click away writes, or holds text that
                // is no value.
                readonly property bool writable: model.writable === true &&
                                                 !!panel.watch && panel.watch.canWrite
                // The value takes text at all: its editor stays made while a
                // write runs, so the typed value, a held text and a confirmed
                // read-back's flash show in it.
                readonly property bool editableRow: model.writable === true
                // What the row is: a value, or in the tree a node above values
                // (a group, a struct, an array, an element of one).
                readonly property string node: typeof model.node === "string" ? model.node : "value"
                readonly property bool isValue: node === "value"
                readonly property bool isGroup: node === "group"
                readonly property int depth: typeof model.depth === "number" ? model.depth : 0
                readonly property bool branch: model.branch === true
                readonly property bool expanded: model.expanded === true
                readonly property int leaves: typeof model.leaves === "number" ? model.leaves : 1
                // Inside a Field in the tree: one read, one outcome, shown on
                // the Field; its members leave Status blank and show its rw.
                readonly property bool nested: model.nested === true
                readonly property int sourceRow: typeof model.sourceRow === "number" ? model.sourceRow : index
                // The cell is open: the same ValueCell as Details'.
                readonly property bool editing: cellLoader.item ? cellLoader.item.open : false
                readonly property bool cellShown: cellLoader.visible
                // A value inside a struct or array Field is written by writing
                // its whole Field: what that covers, and why it can't be.
                readonly property var writeScope: model.writeScope && typeof model.writeScope.field === "string"
                                                  && model.writeScope.field.length > 0 ? model.writeScope : null
                readonly property string writeRefusal: typeof model.writeRefusal === "string" ? model.writeRefusal : ""
                // The write reads the Field again first: the other values keep
                // what the device holds then, not what the row last showed. One
                // quiet line under the cell says so, every time a member is
                // edited; the long explanation is that line's tooltip.
                function tail(path) { return path.substring(Math.max(path.lastIndexOf("."), path.lastIndexOf("/")) + 1) }
                readonly property string scopeNote: {
                    if (!writeScope)
                        return ""
                    const total = writeScope.others + 1
                    const field = tail(writeScope.field)
                    switch (writeScope.kind) {
                    case "elements": return qsTr("Writes all %L1 elements of %2.").arg(total).arg(field)
                    case "values": return qsTr("Writes all %L1 values of %2.").arg(total).arg(field)
                    default: return qsTr("Writes all %L1 members of %2.").arg(total).arg(field)
                    }
                }
                readonly property string scopeDetail: writeScope
                    ? qsTr("Enter reads %1, sets %2 in it and writes all %L3 members back; the other %L4 keep the values the device holds then. If the device changes one of them in between, that change is overwritten.")
                          .arg(tail(writeScope.field)).arg(watchRow.name.substring(nameCell.leafStart)).arg(writeScope.others + 1).arg(writeScope.others)
                    : ""
                readonly property string editorKind: typeof model.editorKind === "string" ? model.editorKind : "text"
                readonly property bool choicesTruncated: model.editorChoicesTruncated === true
                // fromTab: the editor before it moved on here (C2), which
                // opens it even while that editor's write still runs.
                function startEdit(fromTab) {
                    const may = fromTab === true ? editableRow && !!panel.watch && panel.watch.allowMutations
                                                   && panel.watch.connected : writable
                    if (!may && isValue) {
                        panel.sayNotWritable(watchRow)
                        return
                    }
                    if (!may || editing || !cellLoader.item)
                        return
                    watchList.currentIndex = index
                    if (panel.selectable)
                        panel.rows.select(index)
                    panel.writeRefusalText = ""
                    panel.writeRefusalChanges = false
                    panel.writeRefusalLeft = false
                    cellLoader.item.begin()
                }
                // A reading not yet made, and one a newer reading should have
                // replaced (family A6).
                readonly property bool quiet: status === "" || status === "Pending" || status === "Not read" || status === "NotRead"
                readonly property bool waiting: isValue && quiet
                readonly property bool stale: status === "Stale"
                // The form the row shows: its own, else the Watchlist's. A
                // node's own is the one its values share, "mixed" when not.
                readonly property string ownFormat: typeof model.format === "string" && model.format !== "mixed"
                                                    ? model.format : ""
                readonly property string formatName: ownFormat.length > 0 ? ownFormat : panel.format
                readonly property string shownText: typeof model.shownText === "string" && model.shownText.length > 0
                                                    ? model.shownText : text
                // The same as it is drawn, with as many digits after the point as the device says; the whole of it is in the
                // tooltip, and in Copy. Whole where the user's own Limit marks it and the rounding would read as if not.
                readonly property string roundedText: typeof model.roundedText === "string" ? model.roundedText : ""
                readonly property bool isRounded: roundedText.length > 0
                    && (!isValue || beyond === 0 || panel.beyondOf(limit, Number(roundedText)) === beyond)
                readonly property string drawnText: isRounded ? roundedText : shownText
                // A bool's or an enum's word and its code (WL-9 B2): two tones,
                // the code never cut.
                readonly property string valueWord: typeof model.valueWord === "string" ? model.valueWord : ""
                readonly property string valueCode: typeof model.valueCode === "string" ? model.valueCode : ""
                readonly property bool twoTone: isValue && valueWord.length > 0 && !missing
                // Numbers, bools and enums stand on the column's right edge in
                // every form; text stays on the left. An enum is known by its
                // kind, not its type's text, which is its name once the schema
                // gives one.
                readonly property bool leftValue: !isValue || (!twoTone
                    && editorKind !== "enum" && editorKind !== "bool"
                    && !/^(?:[usi](?:8|16|32|64)|f(?:32|64)|bool|enum.*)$/.test(typeText)
                    && !/^[-+]?(?:\d|\.\d|0[xX]|NaN|inf)/.test(shownText))
                // A word only for a problem or a stale value; waiting is "–" alone,
                // its word in the value's tooltip and the row's description.
                // A value inside a Field shares its Field's word, but one its
                // device lacks says so itself.
                // S4-H: past its value's limits, the reading is marked.
                readonly property var limit: panel.limits[watchRow.name]
                readonly property real reading: typeof model.sampleValue === "number" ? model.sampleValue : NaN
                readonly property int beyond: panel.beyondOf(limit, reading)
                // VL-1: what the device declares - the unit, the range line,
                // and a reading past its own range (the user's Limit, more
                // specific, wins the Status word).
                readonly property string unit: typeof model.unit === "string" ? model.unit : ""
                readonly property string limitsHint: typeof model.limitsHint === "string" ? model.limitsHint : ""
                readonly property int rangeBeyond: typeof model.rangeBeyond === "number" && ok ? model.rangeBeyond : 0
                readonly property string rangeStatus: typeof model.rangeStatus === "string" ? model.rangeStatus : ""
                readonly property string rangeWords: typeof model.rangeWords === "string" ? model.rangeWords : ""
                readonly property string rangeText: typeof model.rangeText === "string" ? model.rangeText : ""
                readonly property string defaultShort: typeof model.defaultShort === "string" ? model.defaultShort : ""
                readonly property string defaultWords: typeof model.defaultWords === "string" ? model.defaultWords : ""
                readonly property string defaultText: typeof model.defaultText === "string" ? model.defaultText : ""
                readonly property string editorNow: typeof model.editorText === "string" ? model.editorText : ""
                // 0 polled, 1 pushed by the device, 2 pushed but none for a while (SUB-1),
                // 3 polled and also sent by the device without a subscription (SUB-2).
                readonly property int pushed: typeof model.pushed === "number" ? model.pushed : 0
                readonly property string statusText: beyond !== 0 ? panel.beyondWords(limit, beyond, unit)
                    : rangeBeyond !== 0 && rangeStatus.length > 0 ? rangeStatus
                    : pushed === 2 ? qsTr("No update for %1").arg(panel.durationText(panel.pace.sincePushMs))
                    : ok && setDiffers ? qsTr("Not as saved")
                    : ok || quiet || (nested && !missing) || isGroup ? "" : panel.statusWord(status)
                readonly property string waitingText: waiting ? panel.statusWord(status === "" ? "Not read" : status) : ""
                // rw on every row of a Field, its members and elements included,
                // in the Field's own colour (WL-9 A1). Groups have none.
                readonly property string accessText: !isGroup && typeof model.access === "string" ? model.access : ""
                readonly property string accessWords: accessText === "rw" ? qsTr("read and write")
                                                    : accessText === "r-" ? qsTr("read only") : ""
                readonly property string typeText: typeof model.typeText === "string" ? model.typeText : ""
                // A text held in the row (WL-9 C4): the provider's, or the
                // panel's own for a provider that keeps none.
                readonly property var localHeld: panel.localHeld[watchRow.name] !== undefined ? panel.localHeld[watchRow.name] : null
                readonly property string heldText: typeof model.heldText === "string" && model.heldText.length > 0 ? model.heldText
                                                 : localHeld ? localHeld.text : ""
                readonly property string heldReason: typeof model.heldReason === "string" && model.heldReason.length > 0 ? model.heldReason
                                                   : localHeld ? localHeld.reason : ""
                readonly property string heldKind: typeof model.heldKind === "string" && model.heldKind.length > 0 ? model.heldKind
                                                 : localHeld ? "invalid" : ""
                // The row's write (WL-9 C5): under way, read back otherwise,
                // not read back.
                readonly property int writeOutcome: typeof model.writeOutcome === "number" ? model.writeOutcome : 0
                readonly property bool writing: model.writing === true
                readonly property string writtenText: typeof model.writtenText === "string" ? model.writtenText : ""
                readonly property bool pendingWrite: isValue && writing
                readonly property bool differs: isValue && writeOutcome === panel.outcomeDiffers
                // A mark to show opens the panel's mark slot (and keeps it).
                readonly property bool showsMark: differs || (isValue && pushed > 0)
                onShowsMarkChanged: if (showsMark) panel.marksSeen = true
                Component.onCompleted: if (showsMark) panel.marksSeen = true
                readonly property bool unconfirmed: isValue && writeOutcome === panel.outcomeUnknown && writtenText.length > 0
                readonly property bool isHeld: isValue && heldText.length > 0 && !pendingWrite
                // What the device holds, after the held text's reason: the row's
                // reading in its format; while the one read runs, that; with no
                // reading, nothing.
                readonly property string holdsTail: !isHeld ? ""
                    : !panel.polling && !!panel.watch && panel.watch.pending ? qsTr("reading the device…")
                    : ok && shownText.length > 0 ? qsTr("device holds %1").arg(shownText) : ""
                readonly property string heldLine: holdsTail.length === 0 ? heldReason
                    : qsTr("%1 · %2").arg(heldReason.replace(/\.$/, "")).arg(holdsTail)
                // A read back as written flashes the cell once: the user's.
                onWriteOutcomeChanged: if (writeOutcome === panel.outcomeDone && cellLoader.item) cellLoader.item.flash()
                // The change mark (WL-9 E5): a value whose reading changed, 1 s;
                // a folded node or group for the values under it. Not on the
                // row edited, a held row, a stale one, or an open group.
                readonly property double changedAt: typeof model.changedAt === "number" ? model.changedAt : 0
                readonly property var changedBelow: model.changedBelow !== undefined && model.changedBelow !== null ? model.changedBelow : []
                onChangedAtChanged: if (changedAt > 0) panel.noteChange(changedAt)
                onChangedBelowChanged: {
                    let last = 0
                    for (let i = 0; i < changedBelow.length; ++i)
                        last = Math.max(last, changedBelow[i])
                    if (last > 0)
                        panel.noteChange(last)
                }
                readonly property int changingBelow: {
                    void panel.markClock
                    const now = Date.now()
                    let n = 0
                    for (let i = 0; i < changedBelow.length; ++i)
                        if (now - changedBelow[i] < 1000)
                            ++n
                    return n
                }
                // The cell's editor is open: told by the cell, so the mark
                // never makes the cell while it is worked out.
                property bool cellOpen: false
                readonly property bool changeMarked: {
                    void panel.markClock
                    if (cellOpen || isHeld || stale)
                        return false
                    if (isValue)
                        return changedAt > 0 && Date.now() - changedAt < 1000
                    return !expanded && changingBelow > 0
                }
                // Reports this row's widths again when the panel forgot them.
                readonly property int measureEpoch: panel.measureEpoch
                // After the change has settled (a new zoom's fonts); the timer
                // is the row's own, so a row destroyed meanwhile is not called.
                onMeasureEpochChanged: reportAgain.restart()
                Timer { id: reportAgain; interval: 0; onTriggered: watchRow.report() }
                // Numbers never elide; text, words and summaries do, within the cap.
                function reportValue() {
                    // A node's summary uses the name's room, never the column's.
                    if (!watchRow.isValue)
                        return
                    const width = Math.ceil(valueMetrics.advanceWidth)
                    if (watchRow.leftValue || watchRow.twoTone)
                        panel.noteMeasured(width, 0, 0, false)
                    else
                        panel.noteNumber(width)
                }
                function reportName() {
                    panel.noteName(nameCell.nameLeft + nameCell.naturalWidth, watchRow.depth)
                }
                function report() {
                    watchRow.reportValue()
                    watchRow.reportName()
                    panel.noteMeasured(0,
                                       typeMetrics.text.length > 0 ? typeMetrics.advanceWidth + Type.tight : 0,
                                       statusMetrics.text.length > 0 ? statusMetrics.advanceWidth + Type.tight : 0,
                                       accessText.length > 0)
                    panel.noteShortType(typeShortMetrics.text.length > 0 ? typeShortMetrics.advanceWidth + Type.tight : 0)
                    // Of a value not read yet as well: the column does not move with its first reading.
                    panel.noteUnit(Math.ceil(unitMetrics.advanceWidth))
                }
                readonly property bool ok: status === "Ok"
                // Waiting is not a problem; Stale and failures are.
                // A path this device lacks: said in a quiet word, never read or written.
                readonly property bool missing: status === "Missing" || status === "Unwatchable"
                // No device holds the row (WL-4c): its last value, stale, is
                // the panel's one note, not a warning on every row.
                readonly property bool unbound: Number(model.watchKey) >= 4503599627370496  // 2^52
                readonly property bool problem: !ok && !quiet && !missing && !unbound
                // The sentence a status word stands for, where there is one.
                readonly property string statusDetail: status === "Missing"
                    ? qsTr("%1 is not in this device's descriptor. Kept; read on any device that has it.").arg(name)
                    : status === "Unwatchable" && typeof model.writeRefusal === "string" ? model.writeRefusal : ""
                readonly property bool current: ListView.isCurrentItem && watchList.activeFocus
                // In the selection (the current row stands for it where the
                // rows keep none); drawn strong while the list has the keys,
                // quiet without them, so it stays visible.
                readonly property bool marked: panel.selectable ? model.selected === true
                                                                : ListView.isCurrentItem && watchList.activeFocus
                readonly property bool active: marked && (watchList.activeFocus || rowMenu.visible)
                // Muted text steps up on the quiet fill, to stay readable.
                readonly property color muted: marked && !active ? Theme.textSecondary : Theme.textMuted
                readonly property bool removeShown: !editing && (rowHover.hovered || current)
                readonly property color foreground: active ? Theme.selectedForeground : Theme.textPrimary
                // The value's colour: the change mark's info, a reading's
                // primary, else muted; the selection's foreground on a focused one.
                readonly property color valueInk: active ? Theme.selectedForeground
                                                : beyond !== 0 || rangeBeyond !== 0 ? Theme.warning
                                                : pushed === 2 ? Theme.textMuted
                                                : changeMarked ? Theme.info : ok ? Theme.textPrimary : muted
                // One line, plus the cell's caption while it has something to say.
                readonly property real valueHeight: cellLoader.visible && cellLoader.item
                    ? Math.max(Type.rowHeight, cellLoader.item.implicitHeight) : Type.rowHeight
                // Where this row's columns stand: the panel's, but a name that
                // would drop below its floor takes room from its own type, which
                // gives way at its right (WL-9 A2 step 4).
                readonly property real nameNeed: Math.min(nameCell.naturalWidth, Type.nameFloor)
                readonly property real deficit: isGroup || panel.typeColumn <= 0 ? 0
                    : Math.max(0, Math.min(nameNeed - (panel.valueX - panel.columnGap - nameCell.nameLeft),
                                           panel.typeColumn - panel.typeLeast))
                readonly property real valueLeft: panel.valueX + deficit
                readonly property real typeLeft: panel.typeX + deficit
                // What a keyboard or screen reader user hears: the hidden
                // columns too, and the status the glyph only marks (spec F).
                Accessible.role: panel.treeView ? Accessible.TreeItem : Accessible.ListItem
                Accessible.selectable: panel.selectable
                Accessible.selected: watchRow.marked
                Accessible.expandable: watchRow.branch
                Accessible.expanded: watchRow.branch && watchRow.expanded
                // What a nested row belongs to: "Config", "Phase[2]" (WL-2c).
                readonly property string parentLabel: typeof model.parentLabel === "string" ? model.parentLabel : ""
                // The List's path is heard leaf first: "Gain, in device, Config".
                Accessible.name: [panel.treeView ? watchRow.name.substring(nameCell.leafStart) : pathLabel.spokenName,
                                  watchRow.parentLabel.length === 0 ? (watchRow.isGroup ? "" : qsTr("Field"))
                                  : watchRow.name.charAt(nameCell.leafStart) === "["
                                    ? qsTr("element of %1").arg(watchRow.parentLabel)
                                    : qsTr("member of %1").arg(watchRow.parentLabel),
                                  watchRow.isGroup ? qsTr("group, %L1 watched").arg(watchRow.leaves)
                                  : watchRow.isValue ? ""
                                  : watchRow.node === "array" ? qsTr("array, %L1 watched").arg(watchRow.leaves)
                                  : qsTr("struct, %L1 watched").arg(watchRow.leaves),
                                  watchRow.shownText.length > 0
                                      ? (watchRow.unit.length > 0 ? qsTr("%1 %2").arg(watchRow.drawnText).arg(watchRow.unit)
                                                                  : watchRow.drawnText)
                                      : watchRow.isValue ? "–" : "",
                                  watchRow.typeText,
                                  watchRow.accessWords]
                    .filter(part => part.length > 0).join(", ")
                Accessible.description: [watchRow.isHeld ? (watchRow.heldKind === "refused"
                                             ? qsTr("refused value %1, %2").arg(watchRow.heldText).arg(watchRow.heldLine.replace(/^Refused: /, "").split(" \u00B7 ").join(", "))
                                             : qsTr("value not written %1, %2").arg(watchRow.heldText).arg(watchRow.heldLine.replace(/^Not written: /, "").split(" \u00B7 ").join(", ")))
                                         : "",
                                         watchRow.differs ? qsTr("you wrote %1; the device reads back %2").arg(watchRow.writtenText).arg(watchRow.shownText) : "",
                                         watchRow.changeMarked ? qsTr("changed") : "",
                                         watchRow.pushed === 1 ? panel.pushedWords
                                             : watchRow.pushed === 3 ? panel.unsolicitedWords : "",
                                         watchRow.statusText.length > 0 ? watchRow.statusText : watchRow.waitingText,
                                         watchRow.rangeBeyond !== 0 ? watchRow.rangeWords : "",
                                         watchRow.statusDetail,
                                         watchRow.limitsHint,
                                         watchRow.isValue && watchRow.ownFormat.length > 0
                                             ? qsTr("shown in %1").arg(panel.formatWord(watchRow.ownFormat)) : ""]
                    .filter(part => part.length > 0).join(", ")
                height: valueHeight
                // The row's fill spans the pane (WL-9 E1): stripes, hover and
                // the selection bleed to both edges; a row with line 2 is one
                // stripe over both lines.
                Rectangle {
                    objectName: "watchRowFill"
                    anchors.fill: parent
                    color: watchRow.active ? Theme.stateSelected
                         : watchRow.marked ? Theme.stateSelectedInactive
                         : rowHover.hovered ? Theme.stateHover
                         : watchRow.index % 2 ? Theme.surfaceAlternate : "transparent"
                }
                // Indent guides, as every tree draws them (NT-1), through
                // line 2 too.
                TreeGuides {
                    x: 0
                    y: 0
                    width: watchRow.width
                    height: watchRow.height
                    depth: panel.treeView ? watchRow.depth : 0
                    origin: Type.padding
                    step: Type.indent
                    activeLevel: panel.guideLevel
                    inBranch: watchRow.index >= panel.guideFrom && watchRow.index <= panel.guideTo
                }
                // The change mark's line at the row's left edge, its full height.
                Rectangle {
                    objectName: "watchChangeMark"
                    visible: watchRow.changeMarked
                    x: 0
                    width: 2
                    height: watchRow.height
                    color: Theme.info
                    Accessible.ignored: true
                }
                // The keyboard's row while the list has the keys: a frame inside
                // the row round both lines, the list clipping anything outside it.
                Rectangle {
                    objectName: "watchRowFocusFrame"
                    visible: watchRow.current && !watchRow.editing
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: Type.radius
                    color: "transparent"
                    border.width: 2
                    border.color: Theme.focusRing
                    z: 1
                }
                HoverHandler { id: rowHover }
                TapHandler {
                    id: rowTap
                    // A click selects the row alone, Ctrl+click toggles it,
                    // Shift+click takes the rows from the anchor.
                    onTapped: {
                        const modifiers = rowTap.point.modifiers
                        watchList.currentIndex = watchRow.index
                        if (panel.selectable) {
                            if (modifiers & Qt.ShiftModifier)
                                panel.rows.selectRange(watchRow.index, (modifiers & Qt.ControlModifier) !== 0)
                            else if (modifiers & Qt.ControlModifier)
                                panel.rows.select(watchRow.index, true)
                            else
                                panel.rows.select(watchRow.index)
                            panel.selectionGesture()
                        }
                        if (!watchRow.editing)
                            watchList.forceActiveFocus(Qt.MouseFocusReason)
                    }
                    onDoubleTapped: if (rowTap.point.modifiers === Qt.NoModifier && watchRow.branch)
                                        panel.rows.setExpanded(watchRow.index, !watchRow.expanded)
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: eventPoint => {
                        watchList.currentIndex = watchRow.index
                        // Inside the selection the menu is the selection's.
                        if (panel.selectable && !watchRow.marked)
                            panel.rows.select(watchRow.index)
                        panel.openRowMenu(watchRow.index, watchRow, eventPoint.position.x, eventPoint.position.y)
                    }
                }
                // A folded node's values in brief, in the name's spare room up
                // to the numbers' edge, so no column moves when a row folds; a
                // value held under it puts the error glyph before it.
                ErrorGlyph {
                    id: summaryGlyph
                    objectName: "watchRowSummaryGlyph"
                    readonly property string held: typeof watchRow.model.heldBelow === "string" ? watchRow.model.heldBelow : ""
                    visible: summaryText.visible && held.length > 0
                    x: summaryText.x + summaryText.width - summaryText.contentWidth - Type.spacing - width
                    y: (Type.rowHeight - height) / 2
                    HoverHandler { id: summaryGlyphHover }
                    PlainToolTip { visible: summaryGlyphHover.hovered; text: summaryGlyph.held; delay: 700 }
                }
                Text {
                    id: summaryText
                    objectName: "watchRowSummary"
                    visible: !watchRow.isValue && !watchRow.isGroup && watchRow.text.length > 0 && width > 0
                    readonly property real start: nameCell.x + nameCell.leafEnd + panel.columnGap
                                                  + (summaryGlyph.held.length > 0 ? summaryGlyph.width + Type.spacing : 0)
                    x: start
                    y: 0
                    width: Math.max(0, watchRow.valueLeft + panel.valueColumn - start)
                    height: Type.rowHeight
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignRight
                    textFormat: Text.PlainText
                    text: watchRow.isRounded ? watchRow.roundedText : watchRow.text
                    font.family: Type.fixedFamily
                    font.pointSize: panel.font.pointSize
                    font.italic: watchRow.stale || watchRow.problem
                    color: watchRow.active ? Theme.selectedForeground
                         : watchRow.ok ? Theme.textPrimary : watchRow.muted
                    elide: Text.ElideRight
                    HoverHandler { id: summaryHover }
                    PlainToolTip {
                        visible: summaryHover.hovered && (summaryText.truncated || watchRow.isRounded || summaryGlyph.held.length > 0)
                        text: summaryGlyph.held.length > 0 ? watchRow.text + "\n" + summaryGlyph.held : watchRow.text
                        delay: 700
                    }
                }
                // The tree's chevron, an indent wide at the row's depth; the
                // indent is kept on values, so names of one depth share an x.
                Item {
                    objectName: "watchRowChevron"
                    visible: panel.treeView && watchRow.branch
                    x: Type.padding + watchRow.depth * Type.indent
                    y: 0
                    width: Type.indent
                    height: Type.rowHeight
                    Accessible.ignored: true
                    Chevron {
                        anchors.centerIn: parent
                        width: Type.iconSize
                        height: Type.iconSize
                        open: watchRow.expanded
                        color: watchRow.active ? Theme.selectedForeground : Theme.textSecondary
                    }
                    TapHandler {
                        onTapped: {
                            watchList.currentIndex = watchRow.index
                            panel.rows.setExpanded(watchRow.index, !watchRow.expanded)
                        }
                    }
                }
                // What the row is, in its own slot after the chevron's (the
                // kinds design): folder, {}, [] or a ring. The list has none:
                // every row there is a value.
                KindIcon {
                    visible: panel.treeView
                    x: Type.padding + (watchRow.depth + 1) * Type.indent
                    y: (Type.rowHeight - height) / 2
                    kind: watchRow.node
                    color: watchRow.active ? Theme.selectedForeground : Theme.textSecondary
                }
                // The List's name is the one path label (the review's 14.3):
                // prefix muted, leaf bright, whole segments dropping under one
                // "…" and the leaf eliding last (metrology/…/phaseA/H3). The
                // tree's is the row's own step, eliding in its middle.
                Item {
                    id: nameCell
                    objectName: "watchRowName"
                    readonly property real nameLeft: panel.nameXAt(watchRow.depth)
                    readonly property real naturalWidth: panel.treeView ? Math.ceil(leafMetrics.advanceWidth) : pathLabel.implicitWidth
                    // Where the name's text ends in the cell.
                    readonly property real leafEnd: panel.treeView ? leafText.x + leafText.width : pathLabel.usedWidth
                    x: nameLeft
                    y: 0
                    width: Math.max(1, (watchRow.isGroup ? groupCount.x - panel.columnGap : watchRow.valueLeft - panel.columnGap) - nameLeft)
                    height: Type.rowHeight
                    readonly property int leafStart: typeof watchRow.model.leafStart === "number"
                                                     ? Math.max(0, Math.min(watchRow.name.length, watchRow.model.leafStart)) : 0
                    onNaturalWidthChanged: watchRow.reportName()
                    Component.onCompleted: watchRow.reportName()
                    TextMetrics {
                        id: leafMetrics
                        font.family: panel.font.family
                        font.pointSize: panel.font.pointSize
                        font.weight: leafText.font.weight
                        text: leafText.text
                    }
                    PathLabel {
                        id: pathLabel
                        objectName: "watchRowPath"
                        visible: !panel.treeView
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: parent.height
                        path: panel.treeView ? "" : watchRow.name
                        font: panel.font
                        prefixColor: watchRow.active ? Theme.selectedForeground : watchRow.muted
                        leafColor: watchRow.foreground
                        prefixObjectName: "watchRowPrefix"
                        leafObjectName: "watchRowLeaf"
                        toolTipEnabled: false
                    }
                    Text {
                        id: leafText
                        objectName: "watchRowLeaf"
                        visible: panel.treeView
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width)
                        textFormat: Text.PlainText
                        // A step escapes a "/" or "." of its name; the tree shows the name.
                        text: watchRow.name.substring(nameCell.leafStart).replace(/\\(.)/g, "$1")
                        font.family: panel.font.family
                        font.pointSize: panel.font.pointSize
                        // DemiBold only on groups (the kinds design).
                        font.weight: watchRow.isGroup ? Type.headingWeight : Font.Normal
                        color: watchRow.foreground
                        elide: Text.ElideMiddle
                    }
                    // Edited while polling (WL-5): the live reading beside the
                    // name, "Now 1.48"; a failing read says its status.
                    Text {
                        id: nowText
                        objectName: "watchRowNow"
                        x: nameCell.leafEnd + Type.padding
                        anchors.verticalCenter: parent.verticalCenter
                        // Only the room the editor leaves; none, and its words go
                        // into the editor's description.
                        readonly property real room: cellLoader.item
                            ? cellLoader.x + cellLoader.width - cellLoader.item.editorWidth - nameCell.x - nameCell.leafEnd - 2 * Type.padding
                            : 0
                        width: Math.max(0, Math.min(parent.width - nameCell.leafEnd - Type.padding, room))
                        visible: watchRow.editing && watchRow.isValue && panel.polling && width > Type.bodyPixels * 3
                        textFormat: Text.PlainText
                        text: watchRow.ok ? qsTr("Now %1").arg(watchRow.drawnText) : watchRow.status
                        font.family: Type.fixedFamily
                        font.pointSize: Type.caption
                        color: watchRow.ok ? (watchRow.active ? Theme.selectedForeground : watchRow.muted) : Theme.warning
                        elide: Text.ElideRight
                        Accessible.name: text
                    }
                    HoverHandler { id: nameHover }
                    PlainToolTip {
                        objectName: "watchRowNameTip"
                        visible: nameHover.hovered && (!watchRow.isValue || (panel.treeView ? leafText.truncated : pathLabel.elided))
                        // The whole path, broken after each "/".
                        text: watchRow.isValue ? watchRow.name.replace(/\//g, "/​")
                            : [watchRow.name, watchRow.typeText,
                               watchRow.leaves === 1 ? qsTr("1 value watched") : qsTr("%Ln values watched", "", watchRow.leaves)]
                              .filter(part => part.length > 0).join(" · ")
                        delay: 700
                    }
                }
                // A group shows how many values it holds, right-aligned on the
                // column group's right edge; folded and changing, how many move.
                Text {
                    id: groupCount
                    objectName: "watchGroupCount"
                    visible: watchRow.isGroup
                    x: panel.groupRight - width
                    y: 0
                    height: Type.rowHeight
                    width: implicitWidth
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.StyledText
                    readonly property string count: qsTr("%L1 watched").arg(watchRow.leaves)
                    readonly property string moving: watchRow.changingBelow > 0 && !watchRow.expanded
                                                     ? qsTr("%L1 changing").arg(watchRow.changingBelow) : ""
                    // The tail in the info colour, on a focused selection the
                    // selection's foreground.
                    text: moving.length === 0 ? count
                        : count + " · <font color=\"" + (watchRow.active ? Theme.selectedForeground : Theme.info) + "\">" + moving + "</font>"
                    font.pointSize: Type.caption
                    color: watchRow.active ? Theme.selectedForeground : watchRow.muted
                    Accessible.name: moving.length === 0 ? count : count + ", " + moving
                }
                // The value: a number or a text as it shows in the row's form, or
                // a bool's or an enum's word with its code (WL-9 B2); a write the
                // device read back otherwise has the warning glyph at its left;
                // one not read back shows what was typed, italic, until a reading.
                Item {
                    id: valueBox
                    objectName: "watchValueBox"
                    visible: watchRow.isValue && !watchRow.cellShown
                    x: watchRow.valueLeft
                    y: 0
                    width: panel.valueColumn
                    height: Type.rowHeight
                    readonly property string plain: watchRow.missing ? "–"
                        : watchRow.unconfirmed ? watchRow.writtenText
                        : watchRow.shownText.length > 0 ? watchRow.drawnText : watchRow.waiting ? "–" : ""
                    // All of a number that is drawn with fewer digits, for the tooltip.
                    readonly property string whole: watchRow.isRounded && plain === watchRow.drawnText ? watchRow.shownText : ""
                    TextMetrics {
                        id: valueMetrics
                        font.family: Type.fixedFamily
                        font.pointSize: panel.font.pointSize
                        text: watchRow.drawnText
                        onAdvanceWidthChanged: watchRow.reportValue()
                        Component.onCompleted: watchRow.reportValue()
                    }
                    Label {
                        id: valueText
                        objectName: "watchValueText"
                        visible: !watchRow.twoTone || watchRow.unconfirmed
                        anchors.fill: parent
                        anchors.leftMargin: panel.markSlot
                        anchors.rightMargin: panel.unitSlot
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                        // Not read yet: a dash at the value's alignment, no word.
                        text: valueBox.plain
                        font.family: Type.fixedFamily
                        font.italic: watchRow.unconfirmed || ((watchRow.stale || watchRow.problem) && watchRow.text.length > 0)
                        color: watchRow.unconfirmed && !watchRow.active ? Theme.textSecondary : watchRow.valueInk
                        horizontalAlignment: watchRow.leftValue ? Text.AlignLeft : Text.AlignRight
                        elide: Text.ElideRight
                    }
                    Row {
                        id: twoToneRow
                        objectName: "watchValueTwoTone"
                        visible: watchRow.twoTone && !watchRow.unconfirmed
                        anchors.right: parent.right
                        anchors.rightMargin: panel.unitSlot
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            id: wordText
                            objectName: "watchValueWord"
                            width: Math.max(0, Math.min(implicitWidth, valueBox.width - panel.unitSlot - panel.markSlot - codeText.implicitWidth))
                            textFormat: Text.PlainText
                            text: watchRow.valueWord
                            elide: Text.ElideRight
                            font.family: Type.fixedFamily
                            font.italic: watchRow.stale || watchRow.problem
                            color: watchRow.valueInk
                        }
                        Text {
                            id: codeText
                            objectName: "watchValueCode"
                            visible: watchRow.valueCode.length > 0
                            textFormat: Text.PlainText
                            text: " (" + watchRow.valueCode + ")"
                            font.family: Type.fixedFamily
                            font.italic: watchRow.stale || watchRow.problem
                            color: watchRow.active ? Theme.selectedForeground
                                 : watchRow.changeMarked ? Theme.info : Theme.textSecondary
                        }
                    }
                    ToolIcon {
                        id: readBackGlyph
                        objectName: "watchReadBackGlyph"
                        visible: watchRow.differs
                        width: panel.markSize
                        height: panel.markSize
                        x: 0
                        y: (Type.rowHeight - height) / 2
                        name: "warning"
                        color: Theme.warning
                        Accessible.ignored: true
                    }
                    // Pushed by the device (SUB-1): the arrow onto a tray, where the
                    // read-back glyph would stand; its words in the tooltip. Sent
                    // without a subscription (SUB-2): an arrow into a corner.
                    ToolIcon {
                        objectName: "watchPushedGlyph"
                        visible: watchRow.pushed > 0 && !watchRow.differs
                        width: panel.markSize
                        height: panel.markSize
                        x: 0
                        y: (Type.rowHeight - height) / 2
                        name: watchRow.pushed === 3 ? "incoming" : "download"
                        color: watchRow.active ? Theme.selectedForeground : watchRow.pushed === 2 ? Theme.warning : Theme.textSecondary
                        Accessible.ignored: true
                    }
                    // The unit, left-aligned in the slot; beside a value only.
                    Text {
                        id: unitText
                        objectName: "watchValueUnit"
                        visible: panel.unitSlot > 0 && watchRow.unit.length > 0 && !watchRow.missing
                                 && valueBox.plain !== "–" && valueBox.plain.length > 0
                        x: valueBox.width - panel.unitSlot + Type.groupSpacing
                        width: panel.unitSeen
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: watchRow.unit
                        elide: Text.ElideRight
                        font.family: Type.fixedFamily
                        color: watchRow.active ? Theme.selectedForeground : Theme.textSecondary
                        TextMetrics {
                            id: unitMetrics
                            font: unitText.font
                            text: watchRow.unit
                            onAdvanceWidthChanged: panel.noteUnit(Math.ceil(advanceWidth))
                            Component.onCompleted: panel.noteUnit(Math.ceil(advanceWidth))
                        }
                    }
                    HoverHandler { id: valueHover }
                    PlainToolTip {
                        objectName: "watchValueToolTip"
                        visible: valueHover.hovered && text.length > 0
                        delay: 700
                        // Its words, then the device's range on a line of its own.
                        text: [(watchRow.rangeBeyond !== 0 && watchRow.rangeWords.length > 0
                            ? qsTr("%1. Shown as the device sent it.").arg(watchRow.rangeWords)
                            : watchRow.pushed === 1 && !watchRow.differs && !watchRow.unconfirmed ? panel.pushedWords
                            : watchRow.pushed === 3 && !watchRow.differs && !watchRow.unconfirmed ? panel.unsolicitedWords
                            : watchRow.differs ? qsTr("You wrote %1; the device reads back %2.").arg(watchRow.writtenText).arg(watchRow.shownText)
                            : watchRow.unconfirmed ? qsTr("You wrote %1; it was not read back.").arg(watchRow.writtenText)
                            : watchRow.waitingText.length > 0 ? watchRow.waitingText
                            : (valueText.visible && valueText.truncated) || (twoToneRow.visible && wordText.truncated)
                              ? (watchRow.ownFormat.length === 0 ? watchRow.shownText
                                 : qsTr("%1 · shown in %2").arg(watchRow.shownText).arg(panel.formatWord(watchRow.ownFormat)))
                            : watchRow.ownFormat.length === 0 ? ""
                            : watchRow.ownFormat === panel.format
                              ? qsTr("%1 · shown in %2").arg(watchRow.shownText).arg(panel.formatWord(watchRow.ownFormat))
                            : qsTr("%1 · shown in %2 (the Watchlist shows %3)").arg(watchRow.shownText)
                                  .arg(panel.formatWord(watchRow.ownFormat)).arg(panel.formatWord(panel.format))),
                               valueBox.whole,
                               watchRow.limitsHint].filter((part, at, all) => part.length > 0 && all.indexOf(part) === at).join("\n")
                    }
                }
                // A double-click on the value opens its editor (WL-9 C1), also
                // while the cell lies over the value - a held text, a write, a
                // flash - when the value box hides (WL-9b): the area reaches as
                // far left as the cell shows, its held text included.
                Item {
                    objectName: "watchValueTapArea"
                    readonly property real reach: cellLoader.visible && cellLoader.item
                        ? Math.max(panel.valueColumn, cellLoader.item.editorWidth) : panel.valueColumn
                    visible: watchRow.isValue
                    x: watchRow.valueLeft + panel.valueColumn - reach
                    y: 0
                    width: reach
                    height: Type.rowHeight
                    TapHandler {
                        id: valueTap
                        enabled: watchRow.writable || watchRow.writeRefusal.length > 0
                        onDoubleTapped: if (valueTap.point.modifiers === Qt.NoModifier) watchRow.startEdit()
                    }
                }
                // The editor is Details' own cell, in the Value column: it looks
                // and sizes the same, grows leftwards only as far as its text
                // needs, and keeps the row one line plus its line 2. It also
                // shows a held text, a write under way and a confirmed read-back's
                // flash.
                Loader {
                    id: cellLoader
                    objectName: "watchValueCellLoader"
                    active: watchRow.isValue && (watchRow.editableRow || watchRow.isHeld)
                    visible: item ? (item.open || item.refusal.length > 0 || watchRow.isHeld || watchRow.pendingWrite
                                     || item.flashing) : false
                    x: watchRow.valueLeft
                    y: 0
                    width: panel.valueColumn
                    sourceComponent: ValueCell {
                        objectName: "valueCell"
                        name: watchRow.name
                        value: watchRow.shownText.length > 0 ? watchRow.shownText : "–"
                        rounded: watchRow.isRounded ? watchRow.roundedText : ""
                        valueWord: watchRow.twoTone ? watchRow.valueWord : ""
                        valueCode: watchRow.twoTone ? watchRow.valueCode : ""
                        typeText: watchRow.typeText
                        unit: watchRow.unit
                        unitWidth: panel.unitSeen
                        limitsHint: watchRow.limitsHint
                        beyond: watchRow.rangeBeyond
                        editable: watchRow.editableRow
                        editorText: typeof watchRow.model.editorText === "string" ? watchRow.model.editorText
                            : watchRow.model.sampleExact === true
                                ? (watchRow.model.sampleValue === 0 && 1 / watchRow.model.sampleValue < 0 ? "-0" : String(watchRow.model.sampleValue))
                                : watchRow.text
                        editorKind: watchRow.editorKind
                        editorChoices: watchRow.model.editorChoices !== undefined ? watchRow.model.editorChoices : []
                        defaultText: typeof watchRow.model.defaultText === "string" ? watchRow.model.defaultText : ""
                        choicesTruncated: watchRow.choicesTruncated
                        hexCodes: watchRow.formatName === "hex"
                        highlighted: watchRow.active
                        changed: watchRow.changeMarked
                        heldText: watchRow.isHeld ? watchRow.heldText : ""
                        heldReason: watchRow.isHeld ? watchRow.heldLine : ""
                        heldHint: qsTr("F2 to change it · Esc drops it")
                        pendingText: watchRow.pendingWrite ? watchRow.writtenText : ""
                        reducedMotion: panel.reducedMotion
                        openOnClick: false
                        listOpensOnBegin: false
                        editorRoom: Math.max(0, watchRow.valueLeft - nameCell.nameLeft
                                                - Math.min(panel.treeView ? leafText.implicitWidth : pathLabel.leafImplicitWidth,
                                                           Type.bodyPixels * 3) - Type.tight)
                        captionRoom: Math.max(0, watchRow.valueLeft - nameCell.nameLeft)
                        captionRightRoom: Math.max(0, panel.groupRight - watchRow.valueLeft - panel.valueColumn)
                        note: watchRow.scopeNote
                        noteDetail: watchRow.scopeDetail
                        extraDescription: [watchRow.editing && !nowText.visible && nowText.text.length > 0 ? nowText.text : "",
                                           qsTr("Enter writes; Escape cancels.")].filter(part => part.length > 0).join(" ")
                        // Typing only checks; Enter, Tab, a click away or a choice writes.
                        checkText: function(text) {
                            const result = panel.watch ? panel.watch.editPreview(watchRow.sourceRow, text) : null
                            const error = result && result.error ? result.error : ""
                            return { ok: error.length === 0 && text.length > 0,
                                     error: error.length === 0 && text.length === 0 ? qsTr("Enter a value.") : error,
                                     preview: !error && result && result.preview ? result.preview : "" }
                        }
                        commitText: function(text) { panel.writeRow(watchRow, text) }
                        stepText: function(text, direction) {
                            return panel.watch ? panel.watch.editStep(watchRow.sourceRow, text, direction) : ""
                        }
                        onTextHeld: function(text, reason) { panel.holdRowText(watchRow, text, reason) }
                        onOpenChanged: watchRow.cellOpen = open
                        onTabbed: function(forward) { panel.openNextWritable(watchRow.index, forward) }
                        onFinished: function(byKey) { if (byKey) watchList.forceActiveFocus() }
                    }
                }
                // S4-H: Min, Max, Mean and Age of a value, from the readings
                // the Plot keeps; nothing on a node above values. A bool or
                // an enum has its age only.
                readonly property var recent: panel.extrasWidth > 0 && watchRow.sourceRow >= 0 && !watchRow.isGroup
                                              && panel.plotTraces && panel.extrasTick >= 0
                                              ? panel.plotTraces.recent(watchRow.name) : null
                readonly property bool recentStates: recent !== null && panel.plotTraces.categorical(watchRow.name)
                // S6: how the value compares with the set, read again with
                // every reading and every set.
                readonly property var setEntry: panel.setName.length > 0 && watchRow.sourceRow >= 0 && !watchRow.isGroup
                                                ? (watchRow.text, panel.setValues, panel.watchSets.entry(watchRow.sourceRow)) : null
                readonly property bool setDiffers: setEntry !== null && setEntry.differs === true
                Repeater {
                    model: panel.extrasWidth > 0 && watchRow.sourceRow >= 0 && !watchRow.isGroup ? panel.columnsShown : []
                    Text {
                        id: extraCell
                        required property string modelData
                        objectName: "watchRow_" + modelData
                        // Under its title; where a deep name moved the value aside, as far aside.
                        x: panel.xOf(modelData) + watchRow.valueLeft - panel.valueX
                        width: panel.extraWidth(modelData)
                        height: Type.rowHeight
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignRight
                        font.family: modelData === "age" ? panel.font.family : Type.fixedFamily
                        font.italic: modelData === "saved" && watchRow.setDiffers
                        font.pointSize: panel.font.pointSize
                        textFormat: Text.PlainText
                        elide: Text.ElideLeft
                        color: watchRow.active ? Theme.selectedForeground
                             : modelData === "saved" && watchRow.setDiffers ? Theme.warning
                             : modelData === "age" ? watchRow.muted : Theme.textSecondary
                        text: {
                            if (modelData === "saved")
                                return watchRow.setEntry && watchRow.setEntry.saved !== undefined ? watchRow.setEntry.saved : ""
                            if (modelData === "range")
                                return watchRow.rangeText
                            if (modelData === "default")
                                return watchRow.defaultShort
                            const recent = watchRow.recent
                            if (!recent)
                                return ""
                            if (modelData === "age")
                                return recent.lastUtcMs !== undefined ? panel.ageText(Date.now() - recent.lastUtcMs) : ""
                            if (watchRow.recentStates || !recent.count)
                                return ""
                            return stat.text
                        }
                        readonly property var stat: {
                            const recent = watchRow.recent, name = modelData
                            if (!recent || !recent.count || watchRow.recentStates || (name !== "minimum" && name !== "maximum" && name !== "mean"))
                                return {text: "", whole: ""}
                            // A number format that a person chose comes first, as for the value.
                            return watchRow.ownFormat.length === 0 && panel.format === "original" ? columnRules.drawn(watchRow.name, name, recent[name])
                                                                                                  : {text: panel.statText(recent[name]), whole: ""}
                        }
                        HoverHandler { id: statHover; enabled: extraCell.stat.whole.length > 0 }
                        PlainToolTip {
                            objectName: "watchStatToolTip"
                            visible: statHover.hovered && text.length > 0
                            delay: 700
                            text: extraCell.stat.whole
                        }
                        onTextChanged: if (modelData !== "age") panel.noteStat(implicitWidth)
                        Accessible.ignored: true
                    }
                }
                // A named type in two tones, its scope muted; "…::" while
                // the column gives its scopes way (the review's 14.2).
                TypeLabel {
                    id: typeLabel
                    objectName: "watchRowType"
                    visible: !watchRow.isGroup && panel.typeColumn > 0
                    x: watchRow.typeLeft
                    y: 0
                    width: panel.typeColumn - watchRow.deficit
                    height: Type.rowHeight
                    verticalAlignment: Text.AlignVCenter
                    typeText: watchRow.typeText
                    shortScopes: panel.typeScopesCut
                    nameColor: watchRow.active ? Theme.selectedForeground : Theme.textSecondary
                    scopeColor: watchRow.active ? Theme.selectedForeground
                        : watchRow.marked ? Theme.textSecondary : Theme.textMuted
                    HoverHandler { id: typeHover }
                    PlainToolTip {
                        objectName: "watchRowTypeToolTip"
                        visible: typeHover.hovered && (typeLabel.truncated || typeLabel.cutShown)
                        text: watchRow.typeText
                        delay: 700
                    }
                }
                // rw: each letter, a missing right as "-" in the placeholder colour.
                Row {
                    objectName: "watchRowAccess"
                    visible: !watchRow.isGroup && panel.accessColumn > 0 && watchRow.accessText.length > 0
                    x: panel.accessX
                    y: 0
                    width: panel.accessColumn
                    height: Type.rowHeight
                    readonly property string text: watchRow.accessText
                    Repeater {
                        model: watchRow.accessText.split("")
                        Text {
                            required property string modelData
                            height: Type.rowHeight
                            verticalAlignment: Text.AlignVCenter
                            text: modelData
                            font.family: Type.fixedFamily
                            font.pointSize: Type.caption
                            color: watchRow.active ? Theme.selectedForeground
                                 : modelData === "-" && !watchRow.marked ? Theme.textDisabled : Theme.textSecondary
                        }
                    }
                    HoverHandler { id: accessHover }
                    PlainToolTip {
                        visible: accessHover.hovered && watchRow.accessText.length > 0
                        // A member is written with its whole Field.
                        text: watchRow.nested && watchRow.writeScope && watchRow.accessText === "rw"
                              ? qsTr("%1 · written with all of %2").arg(watchRow.accessWords).arg(watchRow.tail(watchRow.writeScope.field))
                              : watchRow.accessWords
                        delay: 700
                    }
                }
                // A reading's word only when it is not a fresh value: a
                // problem in warning, waiting in muted; the provider's
                // own words in the tooltip.
                Label {
                    id: statusLabel
                    objectName: "watchRowStatus"
                    visible: !watchRow.isGroup && panel.statusColumn > 0 && !panel.statusGlyph
                    x: panel.statusX
                    y: 0
                    width: panel.statusColumn
                    height: Type.rowHeight
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: watchRow.statusText
                    // A reading past the device's own range warns as loudly
                    // as one past the user's Limit (VL-3a O).
                    color: watchRow.active ? Theme.selectedForeground
                         : watchRow.problem || watchRow.beyond !== 0 || watchRow.rangeBeyond !== 0
                           || watchRow.setDiffers ? Theme.warning
                         : watchRow.missing ? Theme.textSecondary : watchRow.muted
                    font.pointSize: Type.caption
                    elide: Text.ElideRight
                    HoverHandler { id: statusRowHover }
                    PlainToolTip {
                        visible: statusRowHover.hovered && statusLabel.text.length > 0
                                 && (statusLabel.truncated || statusLabel.text !== watchRow.status || watchRow.statusDetail.length > 0)
                        text: watchRow.statusDetail.length > 0 ? watchRow.statusDetail : watchRow.status
                        delay: 700
                    }
                }
                // Too little room: the word becomes a mark, the word in its tooltip.
                Item {
                    objectName: "watchRowStatusGlyph"
                    visible: !watchRow.isGroup && panel.statusGlyph
                    x: panel.statusX
                    y: 0
                    width: panel.statusColumn
                    height: Type.rowHeight
                    Text {
                        anchors.centerIn: parent
                        visible: watchRow.statusText.length > 0
                        readonly property bool warns: watchRow.problem || watchRow.beyond !== 0
                                                      || watchRow.rangeBeyond !== 0
                        text: warns ? "!" : "·"
                        font.bold: true
                        color: watchRow.active ? Theme.selectedForeground
                             : warns ? Theme.warning : Theme.textSecondary
                    }
                    HoverHandler { id: glyphHover }
                    PlainToolTip {
                        visible: glyphHover.hovered && watchRow.statusText.length > 0
                        text: watchRow.statusDetail.length > 0 ? watchRow.statusText + "\n" + watchRow.statusDetail
                                                               : watchRow.statusText
                        delay: 700
                    }
                }
                // Measure the type and the word for their columns, shown or
                // not: a hidden Text does not lay itself out, so a column
                // measured from its own label would never appear.
                TextMetrics {
                    id: typeMetrics
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    text: watchRow.typeText
                    onAdvanceWidthChanged: panel.noteMeasured(0, text.length > 0 ? advanceWidth + Type.tight : 0, 0,
                                                              watchRow.accessText.length > 0)
                    Component.onCompleted: panel.noteMeasured(0, text.length > 0 ? advanceWidth + Type.tight : 0, 0,
                                                              watchRow.accessText.length > 0)
                }
                TextMetrics {
                    id: typeShortMetrics
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    text: typeLabel.cut(watchRow.typeText)
                    onAdvanceWidthChanged: panel.noteShortType(text.length > 0 ? advanceWidth + Type.tight : 0)
                    Component.onCompleted: panel.noteShortType(text.length > 0 ? advanceWidth + Type.tight : 0)
                }
                TextMetrics {
                    id: statusMetrics
                    font.family: panel.font.family
                    font.pointSize: Type.caption
                    text: watchRow.statusText
                    onAdvanceWidthChanged: panel.noteMeasured(0, 0, text.length > 0 ? advanceWidth + Type.tight : 0, false)
                }
                // × shows on the row under the pointer and on the current
                // row, one gap after the last column; the keyboard removes with
                // Delete.
                Item {
                    x: panel.removeX
                    y: 0
                    width: panel.removeColumnWidth
                    height: Type.rowHeight
                    Basic.ToolButton {
                        id: remove
                        objectName: "removeWatchButton"
                        anchors.fill: parent
                        visible: watchRow.removeShown
                        focusPolicy: Qt.NoFocus
                        padding: 0
                        text: "×"
                        enabled: !panel.changeLocked
                        font.pointSize: Type.body
                        contentItem: Text {
                            text: remove.text
                            font: remove.font
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: !remove.enabled ? Theme.textDisabled
                                 : remove.hovered ? Theme.textPrimary : Theme.textSecondary
                        }
                        background: Rectangle {
                            // Inside the current row's focus frame.
                            anchors.fill: parent
                            anchors.margins: 3
                            radius: Type.radius
                            color: remove.down ? Theme.statePressed : remove.hovered ? Theme.stateHover : "transparent"
                        }
                        onClicked: panel.removeAt(watchRow.index, true)
                        readonly property string what: watchRow.isValue ? qsTr("Remove %1").arg(watchRow.name)
                            : watchRow.leaves === 1 ? qsTr("Remove the 1 value of %1").arg(watchRow.name)
                            : qsTr("Remove the %Ln values of %1", "", watchRow.leaves).arg(watchRow.name)
                        Accessible.name: what
                        ToolTip.visible: hovered
                        ToolTip.delay: 700
                        // Delete does the same only where this row is all that is selected.
                        readonly property string tip: watchRow.ListView.isCurrentItem && !panel.onSelection(watchRow.index)
                                                      ? qsTr("%1 (Delete)").arg(what) : what
                        ToolTip.text: tip
                    }
                }
            }
            // A focus frame for the list itself: the rows show which is current.
            // Both it and the empty line sit on the view, not on its content.
            Rectangle {
                parent: watchList
                anchors.fill: parent
                color: "transparent"
                border.width: watchList.activeFocus && watchList.currentIndex < 0 ? 2 : 0
                border.color: Theme.focusRing
            }
            Label {
                objectName: "watchEmpty"
                parent: watchList
                anchors.centerIn: parent
                width: parent.width - 2 * Type.padding
                visible: panel.open && panel.count === 0 && !panel.addAvailable
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textMuted
                text: !panel.connected ? qsTr("Connect to a device to watch its Fields.")
                    : panel.treeBoxes ? qsTr("Tick Fields in the Device tree to watch them.")
                    : qsTr("Select a Field in the Device tree, then choose Watch the selected Field in the Watchlist's menu.")
            }
        }
        WatchAddRow {
            id: addRow
            visible: panel.open && panel.addAvailable
            Layout.fillWidth: true
            Layout.rightMargin: panel.scrollReserve
            Layout.minimumHeight: implicitHeight
            Layout.preferredHeight: implicitHeight
            provider: panel.provider
            watch: panel.watch
            reducedMotion: panel.reducedMotion
            // The landing slot while a drag hovers the Watchlist (DD-1).
            landing: watchDrop.containsDrag && (watchDrop.plan !== null || watchDrop.count > 0)
            landingWhere: watchDrop.landingWhere
            landingParts: watchDrop.landingParts
            landingRefusal: watchDrop.refused ? watchDrop.words : ""
            landingDetail: watchDrop.words
            onAdded: (notice, undoable, serial) => {
                panel.say(notice, serial)
                // The last value added, its parents opened, in view.
                const last = panel.count - 1
                const row = panel.rows ? panel.rows.reveal(last) : last
                if (row >= 0)
                    watchList.positionViewAtIndex(row, ListView.Contain)
            }
            onReveal: (row, notice) => {
                const shown = panel.rows ? panel.rows.reveal(row) : row
                if (shown >= 0)
                    panel.moveTo(shown, "select")
                panel.say(notice, 0)
            }
            onLeaveUp: {
                watchList.forceActiveFocus()
                panel.moveTo(watchList.count - 1, "select")
            }
        }
        // Under the "+" row: the room left, and while the list is empty what to do.
        // An open list asks for the room it always did, rows and "+" row included.
        Item {
            visible: panel.open && panel.addAvailable
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.max(0, Math.max(120, Type.rowHeight * 5)
                                                - watchList.Layout.preferredHeight - addRow.implicitHeight)
            Label {
                objectName: "watchEmptyAdd"
                visible: panel.count === 0
                x: Type.padding + Type.indent + Type.tight
                y: Type.tight
                width: parent.width - x - Type.padding
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textMuted
                text: panel.connected ? qsTr("Tick Fields in the Device tree to watch them, or type a path.")
                                      : qsTr("Connect to a device to watch its Fields.")
            }
        }
    }

    // The two read modes: one is always chosen.
    ButtonGroup { id: modes; exclusive: true }
    // So are the two views, in the menu.
    ButtonGroup { id: viewItems; exclusive: true }

    // S6: where a parameter set is saved, and the one compared with.
    FileDialog {
        id: setSaveDialog
        objectName: "watchSetSaveDialog"
        fileMode: FileDialog.SaveFile
        title: qsTr("Save values as a parameter set")
        nameFilters: [qsTr("Parameter sets (*.params)"), qsTr("Text files (*.txt)")]
        defaultSuffix: "params"
        onAccepted: {
            const result = panel.watchSets.save(selectedFile, panel.selectedCount >= 2 ? panel.rows.selectedSourceRows() : [])
            panel.say(result.message || "", 0)
        }
    }
    FileDialog {
        id: setOpenDialog
        objectName: "watchSetOpenDialog"
        fileMode: FileDialog.OpenFile
        title: qsTr("Compare with a parameter set")
        nameFilters: [qsTr("Parameter sets (*.params *.txt)"), qsTr("All files (*)")]
        onAccepted: panel.say(panel.watchSets.load(selectedFile).message || "", 0)
    }

    // Limits (S4-H): Low and High for a value, or every value of a selection;
    // either may stay empty. Opened with what the value has; Enter applies,
    // Esc leaves it, Clear takes them off; a refusal is said under the fields.
    // One step each, with Undo.
    Popup {
        id: limitsForm
        objectName: "watchLimitsForm"
        property int row: -1
        property int many: 0
        property string path: ""
        property string refusal: ""
        // One value's unit and its device's range ("0 to 300"); empty for a selection.
        property string unit: ""
        property string deviceRange: ""
        readonly property string what: many > 0 ? qsTr("%Ln values", "", many) : path
        // Up and Down move a field by the device's step, as in the editor.
        function stepped(field, direction) {
            if (many > 0 || row < 0 || !panel.watch)
                return false
            const sources = panel.sourcesAt(row)
            const moved = sources.length === 1 ? panel.watch.editStep(sources[0], field.text, direction) : ""
            if (moved.length === 0)
                return false
            field.text = moved
            refusal = ""
            return true
        }
        x: Math.round(Math.max(0, (panel.width - width) / 2))
        y: Math.round(Math.min(panel.height - height, Type.rowHeight * 3))
        padding: Type.padding
        focus: true
        background: Rectangle {
            color: Theme.surface
            radius: Type.radius
            border.color: Theme.outline
        }
        contentItem: ColumnLayout {
            spacing: Type.spacing
            Label {
                objectName: "watchLimitsTitle"
                Layout.fillWidth: true
                Layout.maximumWidth: 360
                text: qsTr("Limits of %1").arg(limitsForm.what)
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.textPrimary
            }
            // What the device declares: its own range, not the user's alarm.
            Label {
                objectName: "watchLimitsDeviceRange"
                visible: limitsForm.deviceRange.length > 0
                Layout.fillWidth: true
                Layout.maximumWidth: 360
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                text: limitsForm.unit.length > 0
                      ? qsTr("The device declares %1 %2.").arg(limitsForm.deviceRange).arg(limitsForm.unit)
                      : qsTr("The device declares %1.").arg(limitsForm.deviceRange)
            }
            RowLayout {
                spacing: Type.spacing
                Label { text: qsTr("Low"); color: Theme.textSecondary }
                TextField {
                    id: lowField
                    objectName: "watchLimitLow"
                    Layout.preferredWidth: 110
                    selectByMouse: true
                    placeholderText: qsTr("none")
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    Accessible.name: qsTr("Low limit")
                    onAccepted: panel.applyLimits(false)
                    onTextEdited: limitsForm.refusal = ""
                    Keys.onUpPressed: function(event) { event.accepted = limitsForm.stepped(lowField, 1) || true }
                    Keys.onDownPressed: function(event) { event.accepted = limitsForm.stepped(lowField, -1) || true }
                }
                Label {
                    objectName: "watchLimitUnitLow"
                    visible: limitsForm.unit.length > 0
                    text: limitsForm.unit
                    textFormat: Text.PlainText
                    color: Theme.textSecondary
                }
                // The two bounds apart, so "V" stays with Low and not with "High".
                Label {
                    Layout.leftMargin: Type.spacing * 2
                    text: qsTr("High")
                    color: Theme.textSecondary
                }
                TextField {
                    id: highField
                    objectName: "watchLimitHigh"
                    Layout.preferredWidth: 110
                    selectByMouse: true
                    placeholderText: qsTr("none")
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    Accessible.name: qsTr("High limit")
                    onAccepted: panel.applyLimits(false)
                    onTextEdited: limitsForm.refusal = ""
                    Keys.onUpPressed: function(event) { event.accepted = limitsForm.stepped(highField, 1) || true }
                    Keys.onDownPressed: function(event) { event.accepted = limitsForm.stepped(highField, -1) || true }
                }
                Label {
                    objectName: "watchLimitUnitHigh"
                    visible: limitsForm.unit.length > 0
                    text: limitsForm.unit
                    textFormat: Text.PlainText
                    color: Theme.textSecondary
                }
            }
            Label {
                objectName: "watchLimitsRefusal"
                visible: limitsForm.refusal.length > 0
                Layout.fillWidth: true
                text: limitsForm.refusal
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.error
            }
            RowLayout {
                spacing: Type.spacing
                Button {
                    objectName: "watchLimitsClear"
                    flat: true
                    text: qsTr("Clear")
                    onClicked: panel.applyLimits(true)
                }
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "watchLimitsCancel"
                    flat: true
                    text: qsTr("Cancel")
                    onClicked: {
                        limitsForm.close()
                        watchList.forceActiveFocus()
                    }
                }
                Button {
                    objectName: "watchLimitsApply"
                    highlighted: true
                    text: qsTr("Apply")
                    onClicked: panel.applyLimits(false)
                }
            }
        }
    }

    // A row's menu (right-click, the Menu key or Shift+F10): its number
    // format, which a node gives every value under it, and removing it.
    RowMenu {
        id: rowMenu
        objectName: "watchRowMenu"
        // The row, set at each opening (openRowMenu): the same row number is
        // another value once the view, its order or its folds changed.
        property Item item: null
        readonly property string own: item && typeof item.model.format === "string" ? item.model.format : ""
        // Opened inside a selection of several: the menu is the selection's.
        property int many: 0
        // The values the Plot item would take.
        property int plotCount: 0
        // The array of numbers the row is, or is in; "" with none.
        property string arrayPath: ""
        // A selection's values not as the set has them.
        property int setDiffering: 0
        // Why the Batch cannot take those, in words.
        property string setRefusal: ""
        // A selection's values with a default, as lines for the Batch.
        property var defaultLines: []
        // Why the Batch cannot take them, in words.
        property string defaultsRefusal: ""
        propertiesName: "watchRowProperties"
        onPropertiesRequested: panel.showProperties(rowMenu.item)
        Menu {
            id: rowFormatMenu
            objectName: "watchRowFormatMenu"
            title: qsTr("Number format")
            enabled: panel.formatAvailable
            ButtonGroup { id: rowFormatItems; exclusive: true }
            MenuItem {
                objectName: "watchRowFormat_inherit"
                text: qsTr("Like the Watchlist (%1)").arg(panel.formatWord(panel.format))
                checkable: true
                checked: rowMenu.many === 0 && rowMenu.own.length === 0
                ButtonGroup.group: rowFormatItems
                onTriggered: panel.formatRows(panel.menuRow, "")
            }
            Repeater {
                model: panel.formats
                MenuItem {
                    required property var modelData
                    objectName: "watchRowFormat_" + modelData.name
                    text: modelData.text
                    checkable: true
                    checked: rowMenu.many === 0 && rowMenu.own === modelData.name
                    ButtonGroup.group: rowFormatItems
                    Accessible.description: modelData.tip
                    onTriggered: panel.formatRows(panel.menuRow, modelData.name)
                }
            }
            // Where a row was given its form, every value taken back to
            // Original: the Watchlist's and every row's own.
            MenuSeparator {
                visible: panel.formatsResettable
                height: visible ? implicitHeight : 0
            }
            MenuItem {
                objectName: "watchRowFormatReset"
                visible: panel.formatsResettable
                height: visible ? implicitHeight : 0
                enabled: visible && rowFormatMenu.differ
                leftPadding: panel.checkColumn(rowFormatMenu.count > 0 ? rowFormatMenu.itemAt(0) : null, horizontalPadding)
                text: qsTr("Reset number formats to Original")
                onTriggered: panel.resetFormats()
            }
            property bool differ: false
            onAboutToShow: differ = panel.formatsDiffer()
        }
        // On the live Plot (LP-1), or off it; its readings are kept either way.
        // A selection or a node plots every value in it.
        RowMenuItem {
            id: plotItem
            objectName: "watchRowPlot"
            readonly property var traces: panel.plotTraces
            readonly property bool one: rowMenu.many === 0 && rowMenu.item !== null && rowMenu.item.isValue
            readonly property string path: one ? rowMenu.item.name : ""
            readonly property bool shown: traces !== null && path.length > 0 && traces.plotted.indexOf(path) >= 0
            offered: traces !== null
            able: rowMenu.plotCount > 0
            checkable: one
            checked: shown
            text: (one ? qsTr("Plot") : rowMenu.plotCount === 1 ? qsTr("Plot 1 value")
                       : qsTr("Plot %L1 values").arg(rowMenu.plotCount)) + "\t" + qsTr("Ctrl+P")
            Accessible.description: one && rowMenu.plotCount === 0 ? qsTr("%1 is text; only numbers, booleans and enums are plotted.").arg(path)
                                  : one ? qsTr("Shows the readings of %1 on the Plot.").arg(path)
                                  : rowMenu.plotCount > 0 ? qsTr("Shows their readings on the Plot, or takes them off when all are on it.")
                                                          : qsTr("Nothing here can be plotted.")
            onTriggered: {
                panel.togglePlot(panel.menuRow)
                checked = Qt.binding(() => plotItem.shown)
            }
        }
        RowMenuItem {
            objectName: "watchRowPicture"
            offered: rowMenu.arrayPath.length > 0
            text: qsTr("Show as a picture")
            onTriggered: panel.arrayPictureRequested(rowMenu.arrayPath)
        }
        RowMenuItem {
            objectName: "watchRowBatch"
            offered: panel.batchAvailable
            text: qsTr("Add to Batch") + "\t" + qsTr("Ctrl+B")
            onTriggered: panel.batchRows(panel.menuRow)
        }
        // S6: a value not as the set has it: written back directly, or, for a
        // selection, its saved values as one Batch step.
        RowMenuItem {
            id: savedItem
            objectName: "watchRowWriteSaved"
            readonly property bool one: rowMenu.many === 0 && rowMenu.item !== null && rowMenu.item.setDiffers
            offered: panel.setName.length > 0 && (one || rowMenu.many > 0)
            able: one ? rowMenu.item.writable === true && !panel.changeLocked
                      : rowMenu.setDiffering > 0 && panel.setBatch && rowMenu.setRefusal.length === 0
            text: one ? qsTr("Write the saved value (%1)").arg(rowMenu.item.setEntry.saved)
                      : qsTr("Add %Ln saved values to the Batch", "", rowMenu.setDiffering)
                        + (rowMenu.setRefusal.length > 0 ? "\t" + qsTr("a struct is written whole") : "")
            Accessible.description: one ? "" : rowMenu.setRefusal
            onTriggered: {
                if (one)
                    panel.writeRow(rowMenu.item, rowMenu.item.setEntry.saved)
                else
                    panel.batchDifferences(panel.sourcesAt(panel.menuRow))
            }
        }
        // VL-1: the device's default written back at once, as a saved value
        // is; for a selection, the defaults as one Batch step.
        RowMenuItem {
            id: defaultItem
            objectName: "watchRowWriteDefault"
            readonly property bool one: rowMenu.many === 0 && rowMenu.item !== null && !rowMenu.item.isGroup
                                        && rowMenu.item.defaultText.length > 0
            readonly property var lines: rowMenu.defaultLines
            offered: one || lines.length > 0
            able: one ? rowMenu.item.writable === true && !panel.changeLocked && rowMenu.item.editorNow !== rowMenu.item.defaultText
                         : panel.setBatch && rowMenu.defaultsRefusal.length === 0
            text: one ? qsTr("Write the default (%1)").arg(rowMenu.item.defaultWords.length > 0 ? rowMenu.item.defaultWords : rowMenu.item.defaultText)
                      : qsTr("Add %Ln defaults to the Batch", "", lines.length)
                        + (rowMenu.defaultsRefusal.length > 0 ? "\t" + qsTr("a struct is written whole") : "")
            Accessible.description: one ? "" : rowMenu.defaultsRefusal
            onTriggered: {
                if (one) {
                    panel.writeRow(rowMenu.item, rowMenu.item.defaultText)
                    return
                }
                const result = panel.batch.addPaths(lines)
                panel.say(result.status === "ok" ? qsTr("Added %Ln defaults to the Batch; execute it to write them", "", lines.length)
                                                 : (result.message || qsTr("The defaults were not added to the Batch.")),
                          result.serial || 0)
            }
        }
        // S4-H: a low and a high a reading should stay within.
        RowMenuItem {
            objectName: "watchRowLimits"
            offered: panel.limitsAvailable && rowMenu.item !== null && !rowMenu.item.isGroup
            text: rowMenu.many > 0 ? qsTr("Limits of %Ln values\u2026", "", rowMenu.many) : qsTr("Limits\u2026")
            onTriggered: panel.openLimits(panel.menuRow)
        }
        RowMenuSeparator {}
        RowMenuItem {
            objectName: "watchRowCopy"
            text: (rowMenu.many > 0 ? qsTr("Copy %Ln values", "", rowMenu.many) : qsTr("Copy")) + "\t" + qsTr("Ctrl+C")
            onTriggered: panel.copyRows(panel.menuRow, "lines")
        }
        RowMenuItem {
            objectName: "watchRowCopyValue"
            text: qsTr("Copy value")
            offered: rowMenu.many === 0 && rowMenu.item !== null && rowMenu.item.isValue
            able: offered && rowMenu.item.shownText.length > 0
            onTriggered: panel.copyRows(panel.menuRow, "value")
        }
        RowMenuItem {
            objectName: "watchRowCopyPath"
            text: (rowMenu.many > 0 ? qsTr("Copy %Ln paths", "", rowMenu.many) : qsTr("Copy path")) + "\t" + qsTr("Alt+Shift+C")
            onTriggered: panel.copyRows(panel.menuRow, "paths")
        }
        RowMenuItem {
            objectName: "watchRowCopyTable"
            text: (rowMenu.many > 0 ? qsTr("Copy %Ln values as a table", "", rowMenu.many) : qsTr("Copy as table")) + "\t" + qsTr("Ctrl+Shift+C")
            onTriggered: panel.copyTable(panel.sourcesAt(panel.menuRow))
        }
        RowMenuSeparator {}
        RowMenuItem {
            objectName: "watchRowRemove"
            text: (rowMenu.many === 0 ? qsTr("Remove") : qsTr("Remove %Ln values", "", rowMenu.many))
                  + "\t" + qsTr("Delete")
            able: !panel.changeLocked
            onTriggered: panel.removeAt(panel.menuRow)
        }
        // A held text goes, the row showing what the device holds (WL-9 C4).
        RowMenuItem {
            objectName: "watchRowDropHeld"
            readonly property bool shown: rowMenu.many === 0 && rowMenu.item !== null && rowMenu.item.isHeld === true
            offered: shown
            text: (rowMenu.item && rowMenu.item.heldKind === "refused" ? qsTr("Drop the refused value")
                                                                         : qsTr("Drop the text not written"))
                  + "\t" + qsTr("Esc")
            onTriggered: panel.dropRowHeld(rowMenu.item)
        }
    }
    // Values dropped from the Device tree join the Watchlist (LP-1g3). Over
    // the list itself: a second child of the Pane would change its size.
    DropArea {
        id: watchDrop
        objectName: "watchlistDrop"
        parent: watchList
        anchors.fill: parent
        keys: ["application/x-telemetry-paths"]
        property int count: 0
        // What a drop from the Device tree would do (section 16): the
        // provider's plan, its words on the frame before the release.
        property var plan: null
        readonly property bool refused: !!plan && (plan.status === "refused" || plan.status === "empty")
        readonly property string words: plan ? (refused ? plan.refusal : plan.words)
            : count === 1 ? qsTr("Drop to add to the Watchlist") : qsTr("Drop to add %L1 to the Watchlist").arg(count)
        // The "+" row's landing slot (DD-1): where - at the end, or under
        // the group in the Tree view - and how many.
        readonly property string landingWhere: {
            if (refused || (plan && plan.status === "held"))
                return ""
            const from = plan && typeof plan.from === "string" ? plan.from : ""
            return panel.treeView && from.length > 0 ? qsTr("under %1").arg(from) : qsTr("at the end")
        }
        readonly property var landingParts: {
            if (refused)
                return []
            if (plan && plan.status === "held")
                return [{ text: plan.words || "", kind: "" }]
            // The values new to the Watchlist; those watched already are said apart.
            const values = plan ? (typeof plan.joins === "number" ? plan.joins : plan.count || 0) : count
            const from = plan && typeof plan.from === "string" && !panel.treeView ? plan.from : ""
            const parts = []
            const valueWords = values === 1 ? qsTr("1 value") : qsTr("%L1 values").arg(values)
            parts.push({ text: from.length > 0 ? qsTr("%1 from %2").arg(valueWords).arg(from) : valueWords, kind: "" })
            if (plan && plan.already > 0)
                parts.push({ text: qsTr("%L1 already watched").arg(plan.already), kind: "" })
            if (plan && typeof plan.leftOut === "string" && plan.leftOut.length > 0)
                parts.push({ text: qsTr("%1 left out").arg(plan.leftOut), kind: "" })
            return parts
        }
        onEntered: (drag) => {
            let payload = null
            try { payload = JSON.parse(drag.getDataAsString("application/x-telemetry-paths")) } catch (e) {}
            if (!payload || payload.from === "watchlist") {
                drag.accepted = false
                return
            }
            // A refusal is explained over the frame, then the drop refused.
            if (Array.isArray(payload.items) && panel.drops) {
                plan = panel.drops.plan(payload.items, "watchlist")
                return
            }
            if (!panel.addAvailable) {
                drag.accepted = false
                return
            }
            count = (payload.paths || []).length
        }
        onExited: { count = 0; plan = null }
        onDropped: (drop) => {
            let payload = null
            try { payload = JSON.parse(drop.getDataAsString("application/x-telemetry-paths")) } catch (e) {}
            const refused = watchDrop.refused
            const why = refused ? watchDrop.words : ""
            count = 0
            plan = null
            // A refusal stays said after the release, on the notice line
            // (no silent failure).
            if (refused) {
                if (why.length > 0)
                    panel.say(why, 0)
                // The badge's ghost returns to its source (DD-1).
                DropGhost.refused(watchDrop, watchDrop.Window.window, drop.x, drop.y, payload, panel.reducedMotion)
                return
            }
            if (panel.dropPaths(payload))
                drop.acceptProposedAction()
        }
        Rectangle {
            objectName: "watchlistDropFrame"
            anchors.fill: parent
            visible: watchDrop.containsDrag
            color: "transparent"
            border.width: 2
            border.color: watchDrop.refused ? Theme.error : Theme.focusRing
            // Its words stand in the "+" row's landing slot (DD-1); without
            // the row they stay centred here.
            Row {
                visible: !addRow.visible
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Type.padding
                spacing: Type.tight
                ErrorGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: watchDrop.refused
                }
                Label {
                    objectName: "watchlistDropText"
                    width: Math.min(implicitWidth, watchDrop.width - Type.padding * 4)
                    text: watchDrop.words
                    wrapMode: Text.Wrap
                    color: watchDrop.refused ? Theme.error : Theme.textPrimary
                    padding: Type.tight
                    background: Rectangle { color: Theme.surface; radius: Type.radius }
                }
            }
        }
    }
}
