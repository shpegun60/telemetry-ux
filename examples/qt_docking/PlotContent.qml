import QtQuick
import Telemetry.UX

TracePlot {
    objectName: "plotDock"
    traces: device.watchTraces
    provider: device
}
