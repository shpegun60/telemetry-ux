// The live Plot over samples of the program's own. MIT.
import QtQuick
import Telemetry.UX

TracePlot {
    required property PlotFeed feed
    plot: feed
}
