// A program's own samples on the live Plot, in a plain ApplicationWindow: no SDK,
// no session, no provider. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

ApplicationWindow {
    required property PlotFeed feed
    visible: true
    width: 760
    height: 360
    TracePlot {
        objectName: "ownPlot"
        anchors.fill: parent
        plot: feed
    }
}
