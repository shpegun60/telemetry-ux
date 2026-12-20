// A pane in the Theme's colours, whatever window it stands in. A plain
// ApplicationWindow leaves its controls to the desktop's palette; the panels
// derive from this and write the Theme's roles here, once, so they look the same
// in it as inside TelemetryWindow (which writes the same roles for the window).
// A palette that is one object shared from the Theme singleton was tried and
// declined: it is copied when assigned, so it does not follow a role changed
// afterwards, and it drops every role a host sets on an instance. Roles written
// on the pane keep both. A panel that needs another surface sets `baseFill`; a role a derived
// panel writes again does not win over the one written here (Qt 6.12), only an instance's does.
// MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

Pane {
    // The surface the pane's own controls and fields stand on. A panel on another one sets this:
    // a role written again in a derived panel does not win over the one written here.
    property color baseFill: Theme.surface
    palette.window: Theme.surfaceWindow
    palette.windowText: Theme.textPrimary
    palette.base: baseFill
    palette.alternateBase: Theme.surfaceAlternate
    palette.text: Theme.textPrimary
    palette.button: Theme.buttonFill
    palette.buttonText: Theme.textPrimary
    palette.highlight: Theme.stateSelected
    palette.highlightedText: Theme.selectedForeground
    palette.placeholderText: Theme.textMuted
    palette.mid: Theme.outline
    palette.midlight: Theme.buttonFill
    palette.light: Theme.buttonFillPressed
    palette.dark: Theme.surfaceBar
    palette.shadow: Theme.shadow
    palette.toolTipBase: Theme.surface
    palette.toolTipText: Theme.textPrimary
}
