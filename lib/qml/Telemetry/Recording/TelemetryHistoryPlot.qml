// A recording's values as lines over time, with the Plot's own cursor, zoom, lanes,
// limits and Measure: the newest run, the one being written followed, or the one
// the program chose in its TelemetryHistory.
//
//   TelemetryHistoryPlot { history: past; paths: ["measure/Voltage"] }
//
// Long runs are read as they are needed, never whole into memory. MIT.
import QtQuick
import Telemetry.UX

FocusScope {
    id: root
    property TelemetryHistory history: null
    // What is drawn when a run opens, where the run has it.
    property list<string> paths: []

    implicitWidth: plot.implicitWidth
    implicitHeight: plot.implicitHeight

    Binding { target: root.history; property: "preferredPaths"; value: root.paths }
    Binding { target: root.history; property: "view"; value: plot.view }

    TracePlot {
        id: plot
        objectName: "telemetryHistoryPlot"
        readonly property bool opened: !!root.history && root.history.hasDatabase && root.history.runs.length > 0
        anchors.fill: parent
        focus: true
        traces: root.history ? root.history.traces : null
        recording: true
        curvesFixed: true
        writing: !!root.history && root.history.writing
        runName: opened && root.history.run.name !== undefined ? root.history.run.name : ""
        emptyText: opened ? qsTr("This plot names no values of this run.") : qsTr("Nothing is recorded yet.")
        emptyHint: ""
        waitingText: !!root.history && root.history.loading ? qsTr("Reading the recording…") : qsTr("No readings of these values in this run.")
        message: !root.history ? "" : root.history.problem.length > 0 ? root.history.problem
               : root.history.emptyView ? qsTr("No readings here. Press All to see the whole run.") : ""
    }
}
