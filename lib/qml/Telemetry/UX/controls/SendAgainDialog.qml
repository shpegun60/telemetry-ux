// The one question before a Command, a Service or a Batch is sent: the device wants a person asked (its own sentence),
// or the same was sent before and may have run already, or both. The words come from the backend (CallActions and
// BatchList: question()). It guards against a slip of the hand: nothing on the device waits for it. MIT.
//
// What goes out after Run is exactly what was asked about, on the device that was named, or nothing: run() comes only
// while that is so. Where it is not, the question goes, at once or at Run, and notRun says why in a sentence.
//
//   SendAgainDialog { id: question; of: calls; which: details.selection; now: () => calls.question(); onRun: calls.executeCommand() }
//   question.ask(calls.question())
import QtQuick
import QtQuick.Controls

QuestionDialog {
    id: dialog
    // The device's own sentence, and why it may have run already.
    property string sentence: ""
    property string reason: ""
    // A name for the checks, as the dialog's own: this for the reason, and with "Sentence" after it for the sentence.
    property string wordsName: ""

    // Whose it is: a CallActions, a BatchList or a TelemetrySession. Another one, or its device gone, or its changes
    // turned off, and the question goes.
    property QtObject of: null
    // Which Command or Service of it; "" for a Batch.
    property string which: ""
    // What would be asked now, and whether it could be sent now.
    property var now: () => null
    property var able: () => true
    // What is said where something else would go by now.
    property string changed: qsTr("Not run: its values changed while it was asked about.")
    // Why it was not run, until the next question; "" for nothing.
    property string notRun: ""
    signal run()

    // asked: { title, text, reason, device, on, goes }; a title of its own where there is none.
    function ask(asked, otherwise) {
        notRun = ""
        title = asked.title || otherwise || ""
        sentence = asked.text || ""
        reason = asked.reason || ""
        held.asked = asked
        held.of = of
        held.which = which
        held.locked = locked
        held.stands = true
        open()
    }
    // Which was asked about, the last time.
    readonly property string asked: held.which
    readonly property bool gone: !of || of.connected === false
    readonly property bool locked: !!of && (of.allowMutations === false || of.allowChanges === false)
    QtObject {
        id: held
        property var asked: ({})
        property QtObject of: null
        property string which: ""
        property bool locked: false
        property bool stands: false
        // Why what was asked about is not what would go now; "" while it is.
        function whyNot() {
            if (dialog.of && dialog.of !== of)
                return qsTr("Not run: this is another device now.")
            if (dialog.gone)
                return qsTr("Not run: the connection was lost while it was asked about.")
            if (dialog.locked && !locked)
                return qsTr("Not run: changes were turned off while it was asked about.")
            if (dialog.which !== which)
                return qsTr("Not run: another one was picked while it was asked about.")
            const it = dialog.now() || ({})
            if (it.on !== undefined && it.on !== asked.on)
                return qsTr("Not run: the device was connected anew while it was asked about.")
            // A Batch that asks nothing any more has other items.
            if (it.goes !== asked.goes && (it.goes !== undefined || which.length === 0))
                return dialog.changed
            // The device is called otherwise, or there is another reason to ask. An item's number in the title may be another.
            const words = each => [each.device ?? each.title, each.text, each.reason].map(one => one || "").join("\n")
            if (words(it) !== words(asked))
                return qsTr("Not run: the question is another one now.")
            return ""
        }
        function look() {
            const why = stands ? whyNot() : ""
            if (why.length === 0)
                return
            stands = false
            dialog.notRun = why
            dialog.close()
        }
        // After all that changes with it: a device that has gone takes what was picked along.
        function lookLater() { Qt.callLater(held.look) }
    }
    onOfChanged: held.lookLater()
    onGoneChanged: held.lookLater()
    onLockedChanged: held.lookLater()
    onWhichChanged: held.lookLater()
    Connections {
        target: held.stands ? dialog.of : null
        ignoreUnknownSignals: true
        function onChanged() { held.lookLater() }
    }
    onAboutToHide: held.stands = false
    onAccepted: {
        const why = held.whyNot() || (able() ? "" : qsTr("Not run: something else is on its way to the device."))
        if (why.length > 0)
            notRun = why
        else
            run()
    }

    width: Math.max(280, Math.min(480, (parent ? parent.width : 480) - 32))
    // In a low window the words give way and are scrolled, never the buttons.
    height: Math.min(implicitHeight, (parent ? parent.height : implicitHeight) - 16)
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
    Component.onCompleted: {
        // To run it is never the easy press; and the ring shows where the keys are, for the accent is on the other.
        cancelButton = standardButton(Dialog.Cancel)
        standardButton(Dialog.Ok).text = qsTr("Run")
        byKeys(standardButton(Dialog.Ok))
        byKeys(cancelButton)
    }
    onOpened: words.contentY = 0
}
