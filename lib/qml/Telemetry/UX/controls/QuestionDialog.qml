// A question that stands in the way of a press: in the middle of its window, and Cancel has the keys. It opens under the
// pointer and under the keys that asked. So for as long as a double click takes, no press is an answer, wherever it
// lands, nor is one that began then, nor a key that is held from before: nobody has read a word yet. MIT.
//
//   QuestionDialog {
//       id: question
//       cancelButton: cancel
//       footer: Row {
//           Button { text: qsTr("Replace"); onClicked: …; Component.onCompleted: question.byKeys(this) }
//           Button { id: cancel; text: qsTr("Cancel"); onClicked: question.reject(); Component.onCompleted: question.byKeys(this) }
//       }
//   }
import QtQuick
import QtQuick.Controls

Dialog {
    id: dialog
    // The answer that does nothing.
    property Item cancelButton: null
    // Enter and Space press this button while it has the keys, once for each time they are pressed.
    function byKeys(button) {
        const ours = event => [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)
        button.Keys.pressed.connect(event => {
            event.accepted = ours(event)
            if (event.accepted && !event.isAutoRepeat && !settling.running && !(event.modifiers & ~Qt.KeypadModifier))
                button.click()
        })
        button.Keys.released.connect(event => { event.accepted = ours(event) })
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    // Nor a press beside it, by which it would be gone before it is seen.
    closePolicy: settling.running ? Popup.CloseOnEscape : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onAboutToShow: settling.restart()
    onOpened: {
        if (!cancelButton)
            return
        cancelButton.forceActiveFocus(Qt.TabFocusReason)
        // The second time it has them already, as far as it knows: its ring is to be seen all the same.
        cancelButton.focusReason = Qt.TabFocusReason
    }
    Timer { id: settling; interval: Application.styleHints.mouseDoubleClickInterval }
    // Over all of it, its buttons too: what is pressed here stays here, until it is let go.
    MouseArea {
        parent: dialog.contentItem ? dialog.contentItem.parent : null
        anchors.fill: parent
        z: 1000
        visible: settling.running
        acceptedButtons: Qt.AllButtons
        Accessible.ignored: true
    }
}
