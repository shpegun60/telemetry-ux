// Details over the Batch, each at a width of its own, for the checks of where
// everything stands (DetailsPlaces.cpp). MIT.
import QtQuick
import Telemetry

TelemetryWindow {
    id: window
    width: 1700
    height: 1100
    visible: true

    property alias session: dev
    property real paneWidth: 700
    property real paneHeight: 500

    TelemetrySession {
        id: dev
        objectName: "session"
        allowChanges: true
    }
    EndpointPanel {
        id: details
        objectName: "details"
        width: window.paneWidth
        height: window.paneHeight
        provider: dev.provider
        reducedMotion: true
    }
    BatchPanel {
        objectName: "batch"
        anchors.top: details.bottom
        width: parent.width
        height: parent.height - details.height
        provider: dev.provider
        reducedMotion: true
    }
}
