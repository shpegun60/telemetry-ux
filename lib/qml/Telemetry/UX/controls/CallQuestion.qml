// The question before a TelemetryCommand or a TelemetryService of a program's own is sent with press(): the panels' own
// dialog, in the window where it was pressed. TelemetryCall makes one for each question and puts it away. MIT.
import QtQuick

Item {
    id: question
    // The Command or the Service, and who says what would be asked of it now.
    property QtObject call: null
    property QtObject asker: null
    // "Run" or not; that it is not to be run after all, and why; and it has gone from the window.
    signal answered(bool run)
    signal refused(string why)
    signal closed()
    function ask(asked) { dialog.ask(asked) }
    function close() { dialog.close() }
    SendAgainDialog {
        id: dialog
        objectName: "callQuestionDialog"
        wordsName: "callQuestionWords"
        of: question.call ? question.call.session : null
        which: question.call ? question.call.path : ""
        now: () => question.asker ? question.asker.now() : null
        onRun: question.answered(true)
        onRejected: question.answered(false)
        onNotRunChanged: if (notRun.length > 0) question.refused(notRun)
        onClosed: question.closed()
    }
}
