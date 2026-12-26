// Values of the device as lines over time, declared: the paths, how often, how
// much time is in view. With the Plot's own cursor, zoom, lanes, limits and
// Measure; the curves are the program's, so they are not taken off or dropped on.
//
//   TelemetryPlot { session: dev; paths: ["measure/Voltage", "measure/Current"]; interval: 100; timeSpan: 60000 }
//
//   TelemetryPlot {
//       session: dev
//       TelemetryCurve { path: "measure/Voltage"; color: "#58a6ff" }
//       TelemetryCurve { path: "measure/Current"; multiplier: 10 }
//   }
//
// Read by the session's one reader: no Watchlist behind it and none started. The
// last ten minutes are kept in memory, nothing on the disk. MIT.
import QtQuick
import Telemetry.UX

FocusScope {
    id: root
    property alias session: readings.session
    property alias paths: readings.paths
    default property alias curves: readings.curves
    // How often they are read, and how much of them is in view, in milliseconds.
    property alias interval: readings.interval
    property int timeSpan: 60000
    // The newest readings stay in view, until a person moves the time.
    property alias following: plot.following
    // Why a curve is not drawn; said on the plot too.
    readonly property alias problem: readings.problem
    readonly property alias status: readings.status
    // The readings, for what the plot does not show.
    readonly property alias traces: readings.traces

    implicitWidth: plot.implicitWidth
    implicitHeight: plot.implicitHeight

    TelemetryTraces { id: readings }
    TracePlot {
        id: plot
        objectName: "telemetryPlot"
        anchors.fill: parent
        focus: true
        traces: readings.traces
        curvesFixed: true
        spanSeconds: root.timeSpan / 1000
        message: readings.problem
        emptyText: qsTr("This plot names no values.")
        emptyHint: ""
        waitingText: root.session && root.session.connected ? qsTr("Waiting for the first readings…")
                   : root.session && root.session.refused ? qsTr("This program refuses the device.") : qsTr("No device is connected.")
    }
}
