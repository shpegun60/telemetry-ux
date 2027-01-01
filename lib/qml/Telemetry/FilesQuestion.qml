// The one question of the files, asked by one of their panels: what is to be done with what would be lost, and whether a copy
// goes to the device. Cancel has the keys, Esc is Cancel. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Dialog {
    id: dialog
    objectName: "filesQuestion"
    property TelemetryFiles files: null
    // This panel is the one that asks.
    property bool asks: false
    // Which of them; those of another kind are somebody else's to ask.
    property var kinds: ["copy", "files", "write"]
    // What was pressed here could not be begun, in words.
    signal refused(string words)

    QtObject {
        id: own
        // What is asked, kept while the window goes; and whether it waited behind another.
        property var it: ({})
        property bool following: false
        // The file that something else than Cancel was pressed for, until it is on its way or has ended.
        property string pressed: ""
        readonly property bool several: it.what === "files"
        // A copy that is to go to the device; and why it cannot now, for that may come while it is asked.
        readonly property bool writes: it.what === "write"
        property int asked: 0
        readonly property string over: { void asked; return writes && dialog.visible ? dialog.files.whyNotWrite(it.path, write.back, it.file) : "" }
        // The other way of the two: the copy, or what had been there before.
        function held(how) { void asked; return writes && dialog.visible && dialog.files.whyNotWrite(it.path, how === TelemetryFiles.PutBack, it.file).length > 0 }
        readonly property var rows: several ? it.files : []
        readonly property int others: several ? it.total - rows.length : 0
        readonly property bool one: rows.length === 1
        readonly property string at: it.savedAt ? Panels.timeText(it.savedAt) : ""
        readonly property string title: several ? (one ? qsTr("Replace 1 file?") : qsTr("Replace %L1 files?").arg(rows.length))
                                                : writes ? write.title : qsTr("Replace your copy of %1?").arg(it.name || "")
        readonly property string words: {
            if (writes)
                return write.words
            if (several && it.since)
                return (one ? qsTr("It came there, or was changed, after you chose.") : qsTr("They came there, or were changed, after you chose."))
                       + " " + qsTr("What is there would be lost.")
            if (several)
                return (others === 0 ? (one ? qsTr("It is in this folder already.") : qsTr("They are in this folder already."))
                        : one ? qsTr("1 of the %L1 is in this folder already.").arg(it.total)
                              : qsTr("%L1 of the %L2 are in this folder already.").arg(rows.length).arg(it.total))
                       + " " + qsTr("What is there would be lost.")
            if (!it.known && !it.edited)
                return qsTr("What the device had when it was read is not known, so your copy may hold changes. They would be lost.") + (it.unsure ? " " + it.unsure : "")
            const when = it.edited ? "" : at
            // Of a device without an ID: what comes may be another one's.
            const unsure = it.unsure ? " " + it.unsure : ""
            return unsure.length > 0 ? changedWords(when) + unsure : changedWords(when)
        }
        function changedWords(when) {
            return it.changed === 1 ? (when.length > 0 ? qsTr("1 byte of it was changed, last at %1.").arg(when) : qsTr("1 byte of it was changed."))
                                      + " " + qsTr("The change will be lost.")
                                    : (when.length > 0 ? qsTr("%L1 bytes of it were changed, last at %2.").arg(it.changed).arg(when)
                                                       : qsTr("%L1 bytes of it were changed.").arg(it.changed))
                                      + " " + qsTr("The changes will be lost.")
        }
        // The way on that loses nothing comes first and carries the accent.
        readonly property var answers: {
            const out = []
            if (writes)
                return write.answers
            if (several && others > 0)
                out.push({ text: one ? qsTr("Skip it") : qsTr("Skip them"), safe: true, how: TelemetryFiles.Skip })
            out.push({ text: !several ? qsTr("Replace") : one ? qsTr("Replace it") : qsTr("Replace them"), safe: false, how: TelemetryFiles.Replace })
            return out
        }
        readonly property bool narrow: dialog.width < 26 * Type.bodyPixels
        function look() {
            const question = dialog.asks && dialog.files ? dialog.files.question : ({})
            if (question.number === undefined || !dialog.kinds.includes(question.what)) {
                dialog.close()
            } else if (question.number !== it.number || !dialog.opened) {
                it = question
                dialog.open()
            } else {
                // The same one: its device is called otherwise by now.
                it = question
            }
        }
        function sizeOf(bytes) { return dialog.files ? dialog.files.list.formatSize(bytes) : "" }
        function press(how, opens) {
            if (settling.running)
                return
            const files = dialog.files, path = it.path
            answer(opens ? TelemetryFiles.Cancel : how)
            if (opens)
                files.openBeside(path)
        }
        function answer(how) {
            const number = it.number
            dialog.close()
            pressed = how === TelemetryFiles.Cancel || several ? "" : it.path
            dialog.files.answer(number, how)
            following = dialog.files.question.number !== undefined
        }
    }
    onAsksChanged: asking.start()
    Timer { id: asking; interval: 0; onTriggered: own.look() }
    FilesWrite { id: write; it: own.writes ? Object.assign({ sizeText: own.sizeOf(own.it.size), keptText: own.sizeOf(own.it.kept.size) }, own.it) : ({}) }
    Connections {
        target: own.writes && dialog.visible ? dialog.files : null
        function onWritingChanged() { ++own.asked }
        function onStateChanged() { ++own.asked }
    }
    Connections {
        target: own.pressed.length > 0 ? dialog.files : null
        function onFinished(path, problem) {
            if (path !== own.pressed)
                return
            own.pressed = ""
            if (problem.length > 0 && problem === dialog.files.problem)
                dialog.refused(problem)
        }
    }
    // Another kind may be somebody else's: who asks is chosen anew with each question, before it is told.
    Connections {
        target: dialog.files
        function onQuestionChanged() { Panels.look() }
    }
    // Only the one that asks listens, so `files` knows when nobody is there to ask.
    Connections {
        target: dialog.asks ? dialog.files : null
        function onQuestionChanged() { if (!dialog.files.question.number || (dialog.opened && dialog.files.question.number === own.it.number)) own.look() }
        function onAsked() { own.look() }
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.max(264, Math.min(33 * Type.bodyPixels, (parent ? parent.width : 440) - 2 * Type.groupSpacing))
    modal: true
    title: own.title
    // The next question opens where the last one stood, with its buttons under the pointer: the second press of a double
    // click is not its answer.
    Timer { id: settling; interval: Application.styleHints.mouseDoubleClickInterval }
    onAboutToShow: {
        if (own.following)
            settling.restart()
        own.following = false
    }
    onOpened: {
        cancel.forceActiveFocus(Qt.TabFocusReason)
        // The second time it has them already, as far as it knows: its ring is to be seen all the same.
        cancel.focusReason = Qt.TabFocusReason
    }
    onRejected: own.answer(TelemetryFiles.Cancel)

    contentItem: ColumnLayout {
        spacing: Type.padding
        // The whole place: "bench" alone may be another one.
        Label {
            id: place
            objectName: "filesQuestionPlace"
            visible: text.length > 0
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
            font.family: Type.fixedFamily
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: own.several ? (Qt.platform.os === "windows" ? own.it.folder.replace(/\//g, "\\") : own.it.folder) : ""
            HoverHandler { id: placeHover }
            ToolTip.visible: placeHover.hovered && place.truncated
            ToolTip.text: text
        }
        Label {
            objectName: "filesQuestionWords"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: own.words
        }
        // Of a device without an ID: this may be another one than the copy was read from.
        Label {
            objectName: "filesQuestionUnsure"
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.warning
            text: own.writes && own.it.unsure ? own.it.unsure : ""
        }
        LinkButton {
            objectName: "filesQuestionKept"
            visible: own.writes && write.after !== "partial" && own.it.kept.count > 0
            text: qsTr("Show the earlier files")
            onClicked: Qt.openUrlExternally(dialog.files.transfers.urlOfLocalFile(own.it.kept.folder))
        }
        Label {
            objectName: "filesQuestionOver"
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.warning
            text: own.over.length > 0 ? qsTr("Not to be written now: %1.").arg(own.over) : ""
            Accessible.role: Accessible.AlertMessage
        }
        // Six at most, the rest is counted: a list to look over, not to work through.
        Repeater {
            model: own.rows.slice(0, 6)
            RowLayout {
                id: row
                required property var modelData
                objectName: "filesQuestionRow"
                Layout.fillWidth: true
                Layout.leftMargin: Type.groupSpacing
                spacing: Type.columnGap
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    textFormat: Text.PlainText
                    text: row.modelData.path.substring(1)
                }
                // Where it is narrow the size goes, never the name and the time.
                Label {
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                    readonly property string when: Panels.timeText(row.modelData.savedAt)
                    text: own.narrow ? when : qsTr("%1, saved %2").arg(dialog.files.list.formatSize(row.modelData.size)).arg(when)
                }
            }
        }
        Label {
            visible: own.rows.length > 6
            Layout.leftMargin: Type.groupSpacing
            color: Theme.textSecondary
            text: qsTr("and %L1 more").arg(own.rows.length - 6)
        }
    }
    // Buttons of its own and no DialogButtonBox: that one clears `highlighted`, and takes the keys from a button made late.
    footer: Item {
        implicitHeight: buttons.implicitHeight + 2 * Type.groupSpacing
        Flow {
            id: buttons
            // All in one line, at the right, where that fits.
            readonly property real wanted: { let sum = -spacing; for (const each of children) sum += each.implicitWidth ? each.implicitWidth + spacing : 0; return sum }
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Type.groupSpacing }
            width: Math.min(Math.ceil(wanted), parent.width - 2 * Type.groupSpacing)
            spacing: Type.spacing
            Repeater {
                model: own.answers
                Button {
                    required property var modelData
                    objectName: modelData.name || (modelData.how === TelemetryFiles.Replace ? "filesQuestionReplace" : "filesQuestionSafe")
                    text: modelData.text
                    highlighted: modelData.safe
                    enabled: !own.writes || modelData.opens === true || !own.held(modelData.how)
                    onClicked: own.press(modelData.how, modelData.opens === true)
                }
            }
            Button {
                id: cancel
                objectName: "filesQuestionCancel"
                // The write is past; this only puts the window away.
                text: own.writes && ["partial", "unchecked", "unkept", "differs"].includes(write.after) ? qsTr("Close") : qsTr("Cancel")
                onClicked: if (!settling.running) dialog.reject()
            }
        }
    }
}
