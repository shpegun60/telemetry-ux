// The Watchlist over a backend of someone's own (UX-4d): no provider, no
// session, no protocol - a plain item model and a facet handed to the panel as
// `watch`. The first window has the minimum (rows, Start, Stop, the interval),
// the second a facet that also offers number formats.
import QtQuick
import QtQuick.Window
import Telemetry.UX

Window {
    width: 560
    height: 420
    visible: true
    color: Theme.surfaceWindow
    WatchlistPanel {
        objectName: "ownWatch"
        anchors.fill: parent
        collapsible: false
        framed: false
        watch: ownPoller
        declarations: ownDeclarations
    }
    Window {
        width: 560
        height: 420
        visible: true
        color: Theme.surfaceWindow
        // No provider and no facet: an empty Watchlist that must not be driven.
        WatchlistPanel {
            objectName: "noWatch"
            anchors.fill: parent
            collapsible: false
            framed: false
        }
    }
    Window {
        width: 560
        height: 420
        visible: true
        color: Theme.surfaceWindow
        // A facet whose model is filled after the panel is open.
        WatchlistPanel {
            objectName: "lateWatch"
            anchors.fill: parent
            collapsible: false
            framed: false
            watch: ownLate
        }
    }
    Window {
        width: 560
        height: 420
        visible: true
        color: Theme.surfaceWindow
        WatchlistPanel {
            objectName: "formatWatch"
            anchors.fill: parent
            collapsible: false
            framed: false
            watch: ownFormatted
        }
    }
}
