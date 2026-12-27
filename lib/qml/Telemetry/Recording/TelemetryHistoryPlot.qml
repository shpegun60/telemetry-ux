// A recording's values as lines over time, with the Plot's own cursor, zoom, lanes,
// limits and Measure: the newest run, the one being written followed, or the one
// chosen here. The connection lost and back is the same run going on, with a pause
// where it was away.
//
//   TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
//
// Its run, its values and its zoom are its own: another plot of the same history has
// others. Long runs are read as they are needed, never whole into memory. MIT.
import QtQuick
import Telemetry.UX

FocusScope {
    id: root
    property alias history: look.history
    // What is drawn of a run, where the run has it.
    property alias paths: look.paths
    // The runs of the file, newest first, and the one shown: { title, name, runId, ... }.
    readonly property alias runs: look.runs
    readonly property alias run: look.run
    readonly property alias runIndex: look.runIndex
    readonly property alias allRuns: look.allRuns
    // What the run shown has: { path, states, hasSamples }.
    readonly property alias values: look.values
    // Why it cannot be read; "" while there is nothing to say.
    readonly property alias problem: look.problem
    readonly property alias status: look.status

    // Another of runs; every run on one axis. It stays until another is chosen here.
    function selectRun(index: int): bool { return look.selectRun(index) }
    function selectAllRuns(): bool { return look.selectAllRuns() }

    implicitWidth: plot.implicitWidth
    implicitHeight: plot.implicitHeight

    TelemetryHistoryTraces {
        id: look
        view: plot.view
        // Another run: the whole of it, and nothing pinned on the one before.
        onRunChanged: root.showWhole()
    }
    // The axis counts from the run's start, or is the time of day as a person chose;
    // across every run it is the time of day.
    Binding { target: plot.view; property: "fromStart"; value: look.fromStart }
    Connections {
        target: plot.view
        function onViewChanged() {
            if (look.allRuns)
                plot.view.fromStart = false
            else if (look.fromStart !== plot.view.fromStart)
                look.fromStart = plot.view.fromStart
        }
    }
    Component.onCompleted: showWhole()

    function showWhole() {
        plot.view.fromStart = look.fromStart
        plot.view.clearEnd()
        plot.view.clearReference()
        plot.view.hideCursor()
        plot.view.choosePreset(0)
    }
    TracePlot {
        id: plot
        objectName: "telemetryHistoryPlot"
        readonly property bool opened: look.hasDatabase && look.runs.length > 0
        // Nobody here records into it: a name that is wrong, or a file still to come.
        readonly property bool missing: !look.hasDatabase && look.history && !look.history.recorder && look.history.filePath.length > 0
        anchors.fill: parent
        focus: true
        traces: look.traces
        recording: true
        curvesFixed: true
        writing: look.writing
        runName: opened && look.run.name !== undefined ? look.run.name : ""
        // Why it cannot be read stands over the graph (message), or here where there is none.
        emptyText: look.problem.length > 0 ? look.problem
                 : opened ? qsTr("This plot names no values of this run.")
                 : missing ? qsTr("There is no file %1.").arg(look.history.filePath) : qsTr("Nothing is recorded yet.")
        emptyHint: ""
        waitingText: look.problem.length > 0 ? look.problem
                   : look.loading ? qsTr("Reading the recording…") : qsTr("No readings of these values in this run.")
        message: look.problem.length > 0 ? look.problem : look.emptyView ? qsTr("No readings here. Press All to see the whole run.") : ""
    }
}
