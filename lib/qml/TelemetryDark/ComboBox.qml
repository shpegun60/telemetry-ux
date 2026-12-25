// A compact combo box: the Basic one, a control high, one ▾ chevron as the
// connection selector has, its list rows a row high. Its text field has no
// padding of its own (Basic's 6 px above and below would cut the text at a
// control's height); the control's padding places it.
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T
import Telemetry.UX

Basic.ComboBox {
    id: control
    implicitHeight: Type.controlHeight
    // As wide as its current text; a combo whose bar must not move sets
    // WidestText itself (measuring every choice is costly where the model
    // changes with each sample).
    // A field, as a text field is: the window's fill and a visible border,
    // the focus border in teal. Its own minimum is the content's, not Basic's.
    background: Rectangle {
        implicitWidth: Type.controlHeight * 2
        implicitHeight: Type.controlHeight
        radius: Type.radius
        color: !control.enabled ? Theme.surfaceDisabled
             : control.down ? Theme.statePressed : control.hovered ? Theme.stateHover : Theme.surfaceWindow
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.focusRing : Theme.outline
    }
    topPadding: 0
    bottomPadding: 0
    leftPadding: Type.padding
    rightPadding: Type.padding + (indicator ? indicator.width + Type.spacing : 0)
    contentItem: T.TextField {
        // A bare text field has no width of its own: without this the combo box had
        // its least one and cut every longer word. One pixel for the cursor.
        implicitWidth: Math.ceil(contentWidth) + 1
        padding: 0
        text: control.editable ? control.editText : control.displayText
        enabled: control.editable
        autoScroll: control.editable
        readOnly: control.down
        inputMethodHints: control.inputMethodHints
        validator: control.validator
        selectByMouse: control.selectTextByMouse
        font: control.font
        color: control.enabled ? Theme.textPrimary : Theme.textDisabled
        selectionColor: Theme.stateSelected
        selectedTextColor: Theme.selectedForeground
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Text {
        x: control.width - width - Type.padding
        y: Math.round((control.height - height) / 2)
        text: "▾"
        font.pixelSize: Math.round(Type.bodyPixels * 0.9)
        color: control.enabled ? Theme.textSecondary : Theme.textDisabled
    }
    delegate: Basic.ItemDelegate {
        required property var model
        required property int index
        width: ListView.view.width
        implicitHeight: Type.rowHeight
        verticalPadding: Type.tight
        horizontalPadding: Type.padding
        text: !control.textRole ? model.modelData
            : Array.isArray(control.model) ? model.modelData[control.textRole] : model[control.textRole]
        font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
    }
}
