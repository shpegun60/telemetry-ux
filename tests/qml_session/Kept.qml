// Details and the Batch over one session, as a program shows them, for the
// checks of what they keep when the link ends (KeptDetails.cpp). MIT.
import QtQuick
import Telemetry

TelemetryWindow {
    id: window
    width: 900
    height: 900
    visible: true

    property alias session: dev

    TelemetrySession {
        id: dev
        objectName: "session"
        allowChanges: true
    }
    EndpointPanel {
        id: details
        objectName: "details"
        width: parent.width
        height: parent.height / 2
        provider: dev.provider
        reducedMotion: true
    }
    BatchPanel {
        objectName: "batch"
        anchors.top: details.bottom
        width: parent.width
        height: parent.height / 2
        provider: dev.provider
        reducedMotion: true
    }
}
