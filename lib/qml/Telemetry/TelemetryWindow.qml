// An application window in the panels' own colours: what a plain
// ApplicationWindow leaves to the desktop's palette - its controls' and any
// other's beside the panels - takes the Theme's roles, and follows them. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

ApplicationWindow {
    color: Theme.surfaceWindow
    palette.window: Theme.surfaceWindow
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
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
