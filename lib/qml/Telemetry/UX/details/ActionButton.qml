// A button of the title row: it says what it is doing while it runs
// ("Reading…" in place of "Read"), as wide as the wider of its two words, so
// nothing beside it moves. One that goes, or turns grey, while it has the
// focus gives it away (focusFreed) and never to its neighbour: a second Enter
// must not write or execute (DE-3). MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Button {
    id: button
    property string words: ""
    property string busyWords: ""
    property bool working: false
    property string tip: ""
    // The button had the focus and can hold it no more: the owner finds it a
    // place. shown: the focus was on show, as the keys show it and a click does not.
    signal focusFreed(bool shown)

    text: working && busyWords.length > 0 ? busyWords : words
    Layout.preferredHeight: Type.controlHeight
    Layout.minimumWidth: busyWords.length > 0 ? Math.ceil(busyMetrics.advanceWidth) + leftPadding + rightPadding : 0
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.delay: 700
    ToolTip.text: tip
    Accessible.description: tip
    TextMetrics { id: busyMetrics; font: button.font; text: button.busyWords }

    // Qt takes the focus from a button before it says that the button is grey:
    // whether it was here is remembered.
    property bool holding: false
    property bool showing: false
    function letGo() {
        if (!holding)
            return
        holding = false
        focus = false
        focusFreed(showing)
    }
    onVisualFocusChanged: if (activeFocus) showing = visualFocus
    onActiveFocusChanged: {
        if (activeFocus) {
            holding = true
            showing = visualFocus
        } else if (enabled && visible) {
            holding = false
        }
    }
    onEnabledChanged: if (!enabled) letGo()
    onVisibleChanged: if (!visible) letGo()
}
