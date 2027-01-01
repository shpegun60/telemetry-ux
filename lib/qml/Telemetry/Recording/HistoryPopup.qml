// The ground of the panel's three lists. The Theme's roles are written on it: a popup takes
// the window's palette, and in a plain window that is the desktop's, dark letters on this
// dark ground. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

Popup {
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    margins: Type.padding
    padding: Type.tight
    focus: true
    palette.window: Theme.surface
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surfaceWindow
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
    background: Rectangle {
        color: Theme.surface
        radius: Type.radius
        border.color: Theme.outline
    }
}
