// The questions of a session's files, for a window without their panels, or whose panels do not ask (`questionsShown: false`):
//
//   TelemetryFilesQuestion { files: Device.files }
//   Button { text: "Write the settings"; onClicked: Device.files.write("/cfg/settings.csv") }
//
// - It asks before a copy goes to the device, each time, before a changed copy is replaced, and before files that are there are written over. Where
//   nobody asks, those calls are `false` and nothing is done.
// - `kinds` are those it asks: a program that has a window of its own for some of them names the others, ["write"]. One that nobody here
//   takes, no panel and no `asked` of the program's own, is as where nobody asks.
// - With a panel that asks too there is still one question: it comes in the window that had the keys last.
// - refused(words): what was pressed could not be begun, and why, as `files.problem` has it. closed(): it has gone.
//
// It takes no room. Nothing is asked here before a window closes: that is the panels'. May still change. MIT.
import QtQuick
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Item {
    id: question
    objectName: "filesQuestions"
    property TelemetryFiles files: null
    property var kinds: ["copy", "files", "write"]
    readonly property bool asking: dialog.visible
    signal refused(string words)
    signal closed()

    Accessible.ignored: true
    Component.onCompleted: {
        Panels.enterAsker(own)
        if (!files)
            Listeners.warn(question, "this was not told whose files to ask about. Write files: Device.files")
    }
    Component.onDestruction: Panels.leave(own)
    QtObject {
        id: own
        // Said by FilesPanels.js.
        property bool asks: false
        readonly property TelemetryFiles files: question.files
        readonly property var window: question.Window.window
        readonly property bool there: !!window && question.Window.visibility !== Window.Hidden
        readonly property bool seen: there
        readonly property bool minimal: question.Window.visibility === Window.Minimized
        readonly property bool active: !!question.Window.activeFocusItem
        readonly property bool mayAsk: true
        readonly property var kinds: question.kinds
        onKindsChanged: Panels.look()
        property int touched: 0
        onFilesChanged: Panels.look()
        onThereChanged: Panels.look()
        onMinimalChanged: Panels.look()
        onActiveChanged: if (active) Panels.touch(window)
    }
    FilesQuestion {
        id: dialog
        files: question.files
        kinds: question.kinds
        asks: own.asks
        onRefused: words => question.refused(words)
        onClosed: question.closed()
    }
}
