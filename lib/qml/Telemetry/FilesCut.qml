// The program is to end while a copy is on its way to the device: to wait for it, which closes by itself afterwards, or to cut
// it. One that does not end well leaves the window open, for there is something to be said and done. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Dialog {
    id: dialog
    objectName: "filesCut"
    property TelemetryFiles files: null
    // Nothing is on its way any more; it stays open; it is to be cut.
    signal done()
    signal stays()
    signal cuts()

    QtObject {
        id: own
        property bool waits: false
        property bool failed: false
        // Kept while the window goes.
        property var paths: []
        property string called: ""
        property string to: ""
        function look() {
            if (!dialog.visible)
                return
            if (dialog.files.writing.length > 0) {
                paths = dialog.files.writing
                called = dialog.files.called(paths[0])
                return
            }
            dialog.close()
            if (failed)
                dialog.stays()
            else
                dialog.done()
        }
    }
    onAboutToShow: {
        own.waits = false
        own.failed = false
        own.paths = files.writing
        own.called = own.paths.length > 0 ? files.called(own.paths[0]) : ""
        own.to = files.device.length > 0 ? files.device : qsTr("the device")
    }
    Connections {
        target: dialog.visible ? dialog.files : null
        function onWritingChanged() { ended.start() }
        function onFinished(path, problem) { if (problem.length > 0 && own.paths.includes(path)) own.failed = true }
    }
    // How it ended is said after that it has.
    Timer { id: ended; interval: 0; onTriggered: own.look() }
    FilesNow { id: now; files: dialog.visible ? dialog.files : null }

    anchors.centerIn: parent
    width: Math.max(264, Math.min(33 * Type.bodyPixels, (parent ? parent.width : 440) - 2 * Type.groupSpacing))
    modal: true
    // To which one: there may be several, and of one kind.
    title: own.paths.length === 1 ? Panels.fill(qsTr("%1 is being written to %2"), own.called, own.to) : Panels.fill(qsTr("%1 files are being written to %2"), own.paths.length, own.to)
    onOpened: wait.forceActiveFocus(Qt.TabFocusReason)
    onRejected: stays()

    contentItem: ColumnLayout {
        spacing: Type.padding
        Label {
            objectName: "filesCutWords"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: own.waits ? qsTr("The program closes as soon as that is done. If it does not go well, it stays open and says why.")
                : own.paths.length === 1 ? qsTr("Closing the program now stops it in the middle, and the device's file may be left part old, part new.")
                                         : qsTr("Closing the program now stops them in the middle, and the file that is being written may be left part old, part new.")
        }
        ProgressLine {
            Layout.fillWidth: true
            progress: now.up && now.percent >= 0 ? now.percent / 100 : -1
            running: dialog.visible
            description: dialog.title
            valueText: now.percent >= 0 ? qsTr("%L1 percent").arg(now.percent) : ""
        }
    }
    // As in FilesQuestion.
    footer: Item {
        implicitHeight: buttons.implicitHeight + 2 * Type.groupSpacing
        Flow {
            id: buttons
            // All in one line, at the right, where that fits.
            readonly property real wanted: { let sum = -spacing; for (const each of children) sum += each.visible ? each.implicitWidth + spacing : 0; return sum }
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Type.groupSpacing }
            width: Math.min(Math.ceil(wanted), parent.width - 2 * Type.groupSpacing)
            spacing: Type.spacing
            Button {
                id: wait
                objectName: "filesCutWait"
                visible: !own.waits
                text: qsTr("Wait for it to end")
                highlighted: true
                onClicked: {
                    own.waits = true
                    cancel.forceActiveFocus(Qt.TabFocusReason)
                }
            }
            Button {
                objectName: "filesCutNow"
                text: qsTr("Close now")
                onClicked: {
                    dialog.close()
                    dialog.cuts()
                }
            }
            Button {
                id: cancel
                objectName: "filesCutCancel"
                text: own.waits ? qsTr("Keep it open") : qsTr("Cancel")
                onClicked: dialog.reject()
            }
        }
    }
}
