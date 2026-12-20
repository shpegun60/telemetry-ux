// A device's panels with the connection made in QML: no C++ of this program's
// knows of the device. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    id: window
    width: 1200
    height: 760
    visible: true
    title: dev.connected ? (dev.deviceName || qsTr("Device")) : qsTr("No device")

    // main() may give another port.
    property alias port: dev.port

    TelemetrySession {
        id: dev
        objectName: "session"
        autoConnect: true
        allowChanges: true
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Type.padding
        spacing: Type.padding

        RowLayout {
            TextField { id: address; objectName: "address"; text: dev.host; placeholderText: qsTr("Device address") }
            Button {
                objectName: "connectButton"
                text: dev.connected ? qsTr("Disconnect") : dev.connecting ? qsTr("Cancel") : qsTr("Connect")
                onClicked: {
                    if (dev.connected || dev.connecting)
                        dev.close()
                    else {
                        dev.host = address.text
                        dev.open()
                    }
                }
            }
            Label { objectName: "errorLabel"; text: dev.problem; color: Theme.warning; Layout.fillWidth: true; elide: Text.ElideRight }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Type.padding
            EndpointTreePanel { objectName: "tree"; provider: dev.provider; Layout.preferredWidth: 380; Layout.fillHeight: true }
            EndpointPanel { objectName: "details"; provider: dev.provider; Layout.fillWidth: true; Layout.fillHeight: true }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 300
            spacing: Type.padding
            WatchlistPanel { objectName: "watchlist"; provider: dev.provider; collapsible: false; Layout.fillWidth: true; Layout.fillHeight: true }
            TracePlot { objectName: "plot"; traces: dev.provider.watchTraces; provider: dev.provider; Layout.fillWidth: true; Layout.fillHeight: true }
        }
    }
}
