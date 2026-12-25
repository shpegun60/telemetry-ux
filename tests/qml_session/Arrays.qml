// Two tabs: the arrays' pictures, and the panels that send an array there; for
// ArrayPanel.cpp. MIT.
import QtQuick
import QtQuick.Layouts
import Telemetry

TelemetryWindow {
    id: window
    width: 1000
    height: 640
    visible: true

    property alias session: dev
    property alias panel: arrays
    property int tab: 0
    property bool listening: true
    // What a host was asked to show, and how often it was told to keep the steps.
    property var asked: []
    property int edited: 0

    TelemetrySession { id: dev; allowChanges: true }
    StackLayout {
        id: tabs
        anchors.fill: parent
        currentIndex: window.tab
        TelemetryArrayPanel {
            id: arrays
            objectName: "arrays"
            session: dev
            interval: 100
            onLooksEdited: ++window.edited
        }
        RowLayout {
            EndpointTreePanel { id: tree; objectName: "tree"; provider: dev.provider; Layout.preferredWidth: 380; Layout.fillHeight: true }
            EndpointPanel { id: details; objectName: "details"; provider: dev.provider; Layout.fillWidth: true; Layout.fillHeight: true }
            WatchlistPanel { id: watch; objectName: "watchlist"; provider: dev.provider; collapsible: false; Layout.preferredWidth: 420; Layout.fillHeight: true }
        }
    }
    function show(path) {
        asked = asked.concat([path])
        arrays.path = path
        tab = 0
    }
    // Whether anybody listens to a panel is what its menu goes by.
    Connections { target: window.listening ? tree : null; function onArrayPictureRequested(path) { window.show(path) } }
    Connections { target: window.listening ? details : null; function onArrayPictureRequested(path) { window.show(path) } }
    Connections { target: window.listening ? watch : null; function onArrayPictureRequested(path) { window.show(path) } }
}
