// The one question before a Command, a Service or a Batch is sent: the device wants a person asked (its own sentence),
// or the same was sent before and may have run already, or both. The words come from the backend (CallActions and
// BatchList: question()). It guards against a slip of the hand: nothing on the device waits for it. MIT.
//
//   SendAgainDialog { id: question; onAccepted: calls.executeCommand() }
//   question.ask(calls.question())
import QtQuick
import QtQuick.Controls

Dialog {
    id: dialog
    // The device's own sentence, and why it may have run already.
    property string sentence: ""
    property string reason: ""
    // A name for the checks, as the dialog's own: this for the reason, and with "Sentence" after it for the sentence.
    property string wordsName: ""
    // asked: { title, text, reason }; a title of its own where there is none.
    function ask(asked, otherwise) {
        title = asked.title || otherwise || ""
        sentence = asked.text || ""
        reason = asked.reason || ""
        open()
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.max(280, Math.min(480, (parent ? parent.width : 480) - 32))
    // In a low window the words give way and are scrolled, never the buttons.
    height: Math.min(implicitHeight, (parent ? parent.height : implicitHeight) - 16)
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel
    // Whole, however long the path and the device's name are: cut at its end it would not say which device.
    header: Label {
        objectName: dialog.wordsName + "Title"
        text: dialog.title
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.weight: Type.headingWeight
        color: Theme.textPrimary
        padding: Type.groupSpacing
        bottomPadding: 0
    }
    contentItem: Flickable {
        id: words
        implicitHeight: column.height
        contentHeight: column.height
        clip: contentHeight > height
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: words.interactive ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: [dialog.title, dialog.sentence, dialog.reason].filter(each => each.length > 0).join("\n")
        Column {
            id: column
            width: words.width - (words.interactive ? words.ScrollBar.vertical.width : 0)
            spacing: Type.groupSpacing
            Label {
                objectName: dialog.wordsName + "Sentence"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: dialog.sentence
            }
            Label {
                objectName: dialog.wordsName
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                // A doubt, as everywhere; the words carry it.
                color: Theme.warning
                text: dialog.reason
            }
        }
    }
    // Enter presses the button that has the keys, as Space does: Cancel, until a person goes to Run. Not while it is held
    // from before, for Ctrl+Enter may have asked.
    function pressedBy(button, event) {
        event.accepted = true
        if (!event.isAutoRepeat && !(event.modifiers & ~Qt.KeypadModifier))
            button.click()
    }
    Component.onCompleted: {
        standardButton(Dialog.Ok).text = qsTr("Run")
        for (const which of [Dialog.Ok, Dialog.Cancel]) {
            const button = standardButton(which)
            button.Keys.returnPressed.connect(event => pressedBy(button, event))
            button.Keys.enterPressed.connect(event => pressedBy(button, event))
        }
    }
    // To run it is never the easy press; and the ring shows where the keys are, for the accent is on the other.
    onOpened: {
        words.contentY = 0
        standardButton(Dialog.Cancel).forceActiveFocus(Qt.TabFocusReason)
    }
}
