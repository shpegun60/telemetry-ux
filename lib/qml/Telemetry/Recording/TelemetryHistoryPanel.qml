// What was recorded, in a window: its runs, its values as lines over time, and every
// reading of them as a table.
//
//   TelemetryHistoryPanel { history: past; paths: ["room/Temperature"] }
//
// The newest run is shown, the one being written followed. The list of runs chooses
// another, or all of them one after another; + Value draws any value the run has, and
// one of an earlier run over this one. May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

FocusScope {
    id: panel
    // What is shown: a TelemetryHistory.
    property alias history: look.history
    // What is drawn at first, where the run has it. The person may take it off.
    property alias paths: look.paths
    property string title: qsTr("History")
    // Controls of the program's own, at the end of the line.
    default property alias content: extras.data
    // A RecordedTraces of the program's own in the place of the panel's.
    property var traces: look
    readonly property alias plot: plot
    // The counts of a recording that is written, for the tip of the run.
    property string recordingDetail: ""
    // The recording's file in the system's file manager.
    signal showInFolderRequested(string localPath)

    implicitWidth: plot.implicitWidth
    implicitHeight: plot.implicitHeight
    Layout.fillWidth: true
    Layout.fillHeight: true

    TelemetryHistoryTraces { id: look }

    // Each control once; the plot's line says where it stands.
    HistoryRunPicker {
        id: runs
        history: panel.traces
        recordingDetail: panel.recordingDetail
        onShowInFolderRequested: localPath => panel.showInFolderRequested(localPath)
    }
    HistoryAddValue { id: add; history: panel.traces }
    RowLayout { id: extras; spacing: Type.spacing }

    TracePlot {
        id: plot
        objectName: "historyPlot"
        anchors.fill: parent
        focus: true
        visible: panel.traces.hasDatabase && panel.traces.runIndex >= 0
        traces: panel.traces.traces
        recording: true
        writing: panel.traces.writing
        runName: panel.traces.run.name !== undefined ? panel.traces.run.name : ""
        // Why the recording can't be read stands over the graph (message), or here where there is none.
        emptyText: panel.traces.problem.length > 0 ? panel.traces.problem
                 : panel.traces.allRuns ? qsTr("Choose + Value to plot a value across every run.")
                                        : qsTr("Choose + Value to plot a value recorded in this run.")
        emptyHint: ""
        waitingText: panel.traces.problem.length > 0 ? panel.traces.problem
                   : panel.traces.loading ? qsTr("Reading the recording\u2026")
                   : panel.traces.allRuns ? qsTr("No readings of these values in any run.")
                   : qsTr("No readings of these values in this run.")
        message: panel.traces.problem.length > 0 ? panel.traces.problem
               : panel.traces.emptyView ? (panel.traces.allRuns ? qsTr("No readings here. Press All to see every run.")
                                                                : qsTr("No readings here. Press All to see the whole run.")) : ""
        leading: [
            LayoutItemProxy { target: runs },
            LayoutItemProxy { target: add },
            ToolSeparator {}
        ]
        trailing: [
            LayoutItemProxy { target: extras }
        ]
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
        }
    }
    Component.onCompleted: {
        panel.traces.view = plot.view
        plot.view.choosePreset(0)
    }
    Component.onDestruction: {
        if (panel.traces && panel.traces.view === plot.view)
            panel.traces.view = null
    }
}
