// The panels that draw numbers, over one session, for the checks of how many digits they draw (Decimals.cpp). MIT.
import QtQuick
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    id: window
    width: 1400
    height: 1100
    visible: true

    property alias session: dev
    property alias volts: field.text
    property alias plain: field.value

    TelemetrySession {
        id: dev
        objectName: "session"
        allowChanges: true
    }
    TelemetryField { id: field; objectName: "field"; session: dev; path: "grid/Voltage"; interval: 20 }
    RowLayout {
        anchors.fill: parent
        spacing: 0
        ColumnLayout {
            spacing: 0
            EndpointTreePanel {
                objectName: "tree"
                provider: dev.provider
                previewValues: true
                previewInterval: 1000
                Layout.preferredWidth: 520
                Layout.fillHeight: true
            }
            TracePlot {
                objectName: "plot"
                provider: dev.provider
                reducedMotion: true
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: 420
            }
        }
        ColumnLayout {
            spacing: 0
            WatchlistPanel {
                objectName: "watchlist"
                provider: dev.provider
                collapsible: false
                reducedMotion: true
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
            EndpointPanel {
                objectName: "details"
                provider: dev.provider
                reducedMotion: true
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: 330
            }
            BatchPanel {
                objectName: "batch"
                provider: dev.provider
                reducedMotion: true
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: 260
            }
        }
    }
}
