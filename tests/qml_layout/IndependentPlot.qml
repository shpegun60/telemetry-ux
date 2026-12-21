// The live Plot over a program's own samples (UX-4e): no provider, no session,
// no WatchFrame, no protocol ID - a PlotFeed handed to TracePlot.
import QtQuick
import QtQuick.Window
import Telemetry.UX

Window {
    width: 760
    height: 360
    visible: true
    color: Theme.surfaceWindow
    TracePlot {
        objectName: "ownPlot"
        anchors.fill: parent
        plot: analyzerPlot
    }
}
