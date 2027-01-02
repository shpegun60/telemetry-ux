// The question before a TelemetryCommand or a TelemetryService of a program's own is sent with press(): the panels' own
// dialog, in the window where it was pressed. TelemetryCall makes one for each question and puts it away. MIT.
import QtQuick

Item {
    id: question
    // "Run" or not; and it has gone from the window.
    signal answered(bool run)
    signal closed()
    function ask(asked) { dialog.ask(asked) }
    function close() { dialog.close() }
    SendAgainDialog {
        id: dialog
        objectName: "callQuestionDialog"
        wordsName: "callQuestionWords"
        onAccepted: question.answered(true)
        onRejected: question.answered(false)
        onClosed: question.closed()
    }
}
