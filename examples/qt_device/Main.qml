// Your window: widgets of your own beside ready panels and a plot. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    id: window
    width: 1000
    height: 620
    visible: true
    title: qsTr("Thermostat")
    property alias port: dev.port

    TelemetrySession {
        id: dev
        objectName: "session"
        autoConnect: true
        allowChanges: true
        watchPaths: ["room"]
    }
    TelemetryField { id: temperature; objectName: "temperature"; session: dev; path: "room/Temperature" }
    TelemetryField { id: target; objectName: "target"; session: dev; path: "room/Settings.target" }
    TelemetryField { id: uptime; objectName: "uptime"; session: dev; path: "system/Uptime" }
    TelemetryCommand { id: restart; objectName: "restart"; session: dev; path: "system/Restart" }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Type.padding
        spacing: Type.groupSpacing

        ColumnLayout {
            Layout.preferredWidth: 280
            Layout.minimumWidth: 150
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: Type.groupSpacing
            spacing: Type.groupSpacing

            Label {
                objectName: "reading"
                text: temperature.available ? Number(temperature.value).toFixed(1) + " " + temperature.unit : "–"
                font.pointSize: Type.heading * 2
            }
            Label { text: target.available ? qsTr("Keep %1 %2").arg(target.text).arg(target.unit) : temperature.problem }
            Slider {
                objectName: "slider"
                Layout.fillWidth: true
                from: target.low ?? 0
                to: target.high ?? 1
                stepSize: 0.5
                value: target.wanted ?? 0
                enabled: target.writable
                onMoved: target.write(value)
            }
            RowLayout {
                visible: dev.connected
                Button {
                    objectName: "restartButton"
                    text: qsTr("Restart")
                    enabled: restart.available && !restart.busy
                    onClicked: restart.execute()
                }
                Label { text: uptime.available ? qsTr("up %1 s").arg(Math.floor(uptime.value)) : "" }
            }
            Button {
                visible: !dev.connected
                text: dev.connecting ? qsTr("Connecting…") : qsTr("Connect")
                enabled: !dev.connecting
                onClicked: dev.open()
            }
            Label {
                visible: text.length > 0
                text: dev.problem || target.writeOutcomeText || restart.outcomeText
                color: Theme.warning
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Item { Layout.fillHeight: true }
        }
        EndpointTreePanel {
            objectName: "tree"
            provider: dev.provider
            Layout.preferredWidth: 300
            Layout.minimumWidth: 150
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        ColumnLayout {
            spacing: Type.groupSpacing
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 400
            Layout.minimumWidth: 340
            TelemetryPlot {
                objectName: "plot"
                session: dev
                paths: ["room/Temperature", "room/Settings.target"]
                interval: 200
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
            WatchlistPanel {
                objectName: "watchlist"
                provider: dev.provider
                collapsible: false
                Layout.fillWidth: true
                Layout.preferredHeight: 250
            }
        }
    }
}
