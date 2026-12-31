// Asks before what may have run on the device already is sent to it again: a Command or a Service whose answer was
// lost, items of a Batch. The words come from the backend (CallActions, BatchList: repeatWords()). MIT.
//
//   SendAgainDialog { id: again; onAccepted: calls.executeCommand() }
//   again.ask(calls.repeatWords())
import QtQuick
import QtQuick.Controls

Dialog {
    id: dialog
    property string words: ""
    // A name for the checks, as the dialog's own.
    property string wordsName: ""
    function ask(said) {
        words = said
        open()
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.max(280, Math.min(480, (parent ? parent.width : 480) - 32))
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel
    Label {
        objectName: dialog.wordsName
        width: parent.width
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: dialog.words
    }
    Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Send again")
    // Cancel is the default: sending again is never the easy press.
    onOpened: standardButton(Dialog.Cancel).forceActiveFocus()
}
