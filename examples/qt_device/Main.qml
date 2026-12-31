// Your window. Nothing is written to the device until a control is used.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.Serial
import "Rules.js" as Rules

TelemetryWindow {
    width: 900; height: 600; visible: true
    title: Device.deviceName || Qt.application.name

    TelemetryField { id: temperature; session: Device; path: "room/Temperature" }
    TelemetryField { id: limit; session: Device; path: "room/Limit" }
    TelemetryCommand { id: restart; session: Device; path: "system/Restart" }
    Heating { id: heating; session: Device }
    property var last: null // what was used last: the line under the buttons says what became of it

    ColumnLayout {
        anchors { fill: parent; margins: Type.padding }
        TelemetryConnectionBar { session: Device; Layout.fillWidth: true; links: [SerialLink {}] }
        Label {
            text: temperature.text + " " + temperature.unit; font.pointSize: Type.heading * 2
            color: temperature.status === Telemetry.Ok ? Theme.textPrimary : Theme.textMuted // quiet: it is not read now
        }
        Label { text: Rules.mood(temperature.value, limit.value) }
        RowLayout {
            Slider {
                id: slider
                property var held // while it is pulled: the device gets the place where it is let go, not those on the way
                from: limit.low ?? 0; to: limit.high ?? 1; stepSize: 0.5; value: limit.wanted ?? 0
                enabled: limit.writable && limit.value !== undefined
                onMoved: { if (pressed) held = value; else limit.write(value) }
                onPressedChanged: {
                    if (!pressed && held !== undefined && held !== limit.wanted) { last = limit; limit.write(held) }
                    held = undefined
                }
            }
            Label { text: (slider.held ?? limit.text) + " " + limit.unit }
            Button { text: "Warmer"; enabled: limit.writable; onClicked: { last = heating; heating.warmer() } }
            Button { text: "Restart"; enabled: restart.available; onClicked: { last = restart; restart.execute() } }
        }
        RowLayout {
            Label {
                text: last === limit ? limit.writeOutcomeText : last === restart ? restart.outcomeText : last === heating ? heating.said : ""
                wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            TabBar {
                id: pages
                TabButton { text: "Plot" }
                TabButton { text: "Files" }
            }
        }
        StackLayout {
            currentIndex: pages.currentIndex
            TelemetryPlot { session: Device; paths: ["room/Temperature", "room/Limit"] }
            RowLayout {
                spacing: 0
                TelemetryFilesPanel { files: Device.files }
                TelemetryFilesTabs { files: Device.files }
            }
        }
        TelemetryLogPanel { log: Device.log; Layout.fillWidth: true; Layout.preferredHeight: 185 }
    }
}
