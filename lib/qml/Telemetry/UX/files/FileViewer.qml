// One file in the viewer: its format's own view when a codec read it, a table
// when it is CSV, text when it is text, hex always, with a switch between the
// ones it has. Hex edits the bytes once Edit is on; Read again from the
// device asks first when edits are not saved. MIT.
//
// Editing's actions - Edit and Save, as pictograms (FileEditTools) - are on the
// viewer's top row, and in the `⋯` menu where the row is too short for them; a host with a toolbar of its own sets editToolsShown to false
// and puts a FileEditTools there for the viewer in front, as an editor's toolbar
// acts on the editor in front. That one has Write to the device too, for the host
// hears it; on the viewer's own row nobody would. Either calls
// startEditing(), stopEditing(), save(); askDiscard() and saveCopy() are
// also in the `⋯` menu. A host that offers the file's actions elsewhere -
// a tab's right-click menu - sets menuButtonShown to false; the top row then
// appears only for a file with more than one view, to switch between them.
//
// The host gives `content`, a FileContent - usually a row of OpenFiles, whose
// role of that name fills it in a view's delegate - and answers the requests:
// reloadRequested() to read the device's file again, cancelRequested() while
// it is being read, openExternallyRequested and showInFolderRequested with
// the local file, closeRequested. The file's actions are in its `⋯` menu (and
// the host's tab menu), not in a row of buttons. Save a copy as… writes what
// the tab shows itself (saveCopy()).
//
// The viewer is an UndoScope for its file's history (UR-1): Ctrl+Z anywhere
// in it takes back the bytes' last step through the window's UndoRouter, and
// the router's Undo acts on this file once the keys have been here; a host's
// UndoButtons and Edit menu follow.
//
// The footer says first how the copy stands with the device's file (FL-1e):
// the same, changed on this computer, written and read back, changed
// on the device since it was read, not known, read-only - "· not connected"
// while its device is not (deviceConnected) - then its size, format and
// path; the copy's path and the times on hover. A change of it is
// announced to a screen reader. A descriptor whose fingerprint is not the
// connected device's says so over its view (FL-1f).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

ThemedPane {
    id: viewer
    objectName: "fileViewer"
    padding: 0
    UndoScope.history: content ? content.history : null

    required property var content
    property bool retiring: false
    // The owner calls this before releasing the viewer. Its decoded child is
    // prepared while it still has a live context, before Loader clears it.
    function prepareForUnload() {
        if (retiring)
            return
        retiring = true
        if (decodedView) {
            decodedView.prepareItem()
            decodedView.setSource("")
        }
        if (moreMenu)
            moreMenu.close()
    }
    // No external callbacks during context teardown. The owner calls prepare
    // explicitly, or OpenFiles announces logical retirement before removal.
    Component.onDestruction: retiring = true
    // The host can read the device's file again (connected, the file listed).
    property bool reloadable: false
    // This copy's device is the one connected: the state line says
    // "· not connected" otherwise. As reloadable unless the host says.
    property bool deviceConnected: reloadable
    // After "Read-only · " in the state line, why in a few words ("made by
    // the device's firmware"); the host's, as its read-only reason is.
    property string readOnlyNote: ""
    // "decoded", "table", "text" or "hex"; empty for the format's own first choice.
    property string mode: ""
    // Editing's pictograms on the top row; false when the host has them on its toolbar.
    property bool editToolsShown: true
    // The `⋯` button on the top row; false when the host has one of its own.
    property bool menuButtonShown: true
    // The device's file, saved where the person says: a pictogram on the top row and an item of the `⋯` menu, and
    // downloadRequested() from both. For a host without a list and a toolbar that have it. This and what
    // stands below down to `low` may still change.
    property bool downloadOffered: false
    // This is the device's file, beside a copy that was changed: the footer says so.
    property bool ofDevice: false
    // What this file waits for before it is read, "capture.bin, 30 %" (DeviceFileTransfers::waitingFor): then
    // nothing is said to be read. waitingWords: a sentence of the host's in its place.
    property string waitingFor: ""
    property string waitingWords: ""
    // Whether a copy can be changed here. Without it nothing says Restore, and Save a copy as… is there only where it is
    // another thing than Download: what is shown is not what the device has, or the device is away.
    property bool changesOffered: true
    // Taken away while somebody types: what is typed so far stays, to be saved or discarded.
    onChangesOfferedChanged: if (!changesOffered && !editToolsShown && content && content.editing) content.editing = false
    // Read again asks about edits not saved, for they would go. False where the host opens the device's file beside them.
    property bool reloadAsks: true
    // Where Save a copy as… begins; empty: at the copy itself. copySaved() says where one went.
    property alias saveFolder: hexPane.saveFolder
    // The copy, written to the device: a pictogram beside Download and an item of the `⋯` menu, and writeRequested() from both, for a
    // host that asks and writes. writeBlocked: why not now, in a few words, "" where it can be.
    property bool writeOffered: false
    property string writeBlocked: ""
    signal writeRequested()
    // There are earlier files of this name: an item of the `⋯` menu, and earlierRequested() from it. menuOpening() comes before that menu, for a host that
    // looks for them only then.
    property bool earlierOffered: false
    signal earlierRequested()
    signal menuOpening()
    // Undo and Redo of the file's bytes in the `⋯` menu: for a window that has no Undo of its own.
    property bool undoOffered: false
    // Its bytes are being edited, or were and are not saved: Ctrl+S saves them then, and Download gives that key up.
    readonly property bool edited: ready && (content.editing || content.modified)
    // A low window: no line at the foot. The host says its words, footerText, elsewhere.
    property bool low: false
    readonly property alias footerText: footer.text
    readonly property bool ownBytes: ready && (content.modified || content.savedDiffers > 0 || content.devicePath.length === 0 || !deviceConnected)
    signal downloadRequested()
    signal copySaved(string localFile)
    // The host shows the device's endpoints and answers endpointRequested; a
    // decoded view then offers them from its rows.
    property bool endpointsShown: false
    readonly property bool ready: !!content && content.loaded
    readonly property bool reading: !!content && content.loading
    readonly property string problem: content ? content.problem : ""
    // A codec took the file for its own and could not read it (codecProblem says why).
    readonly property bool codecFailed: ready && !!content.codecProblem && content.codecProblem.length > 0
    // Nothing is shown until the file has been read.
    readonly property string shownMode: !ready ? "" : offers(mode) ? mode
        : content.decoded ? "decoded" : content.tabular ? "table" : content.textual ? "text" : "hex"
    readonly property int modeCount: (offers("decoded") ? 1 : 0) + (offers("table") ? 1 : 0)
        + (offers("text") ? 1 : 0) + (offers("hex") ? 1 : 0)
    // What the sentences here call it: the device's name or the local file's, and the path where the device has two of that name, which is known once it is connected.
    readonly property string fileName: {
        if (!content)
            return ""
        void content.connectedFingerprint
        return content.called
    }

    // A decoded view's row asks for its endpoint. For "details" and "tree" path
    // is the endpoint's, without member or #call; for "watchlist" and "plot" it
    // is the row's own value path, member or element included, and only a
    // Field's rows ask these.
    signal endpointRequested(string path, string place)
    signal reloadRequested()
    signal cancelRequested()
    signal openExternallyRequested(string localFile)
    signal showInFolderRequested(string localFile)
    signal closeRequested()
    // A program of one's own for the device that this descriptor describes, asked from the row
    // over it. The button is there only where a host listened when the viewer was made. May still change.
    signal programRequested(string localFile)
    // False where the host has nobody to make one after all. May still change.
    property bool programShown: true
    QtObject {
        id: heard
        property bool program: false
        // The keys are on Cancel, while the file is read.
        property bool keysOnCancel: false
        // Somebody makes programs, and this is what one is made from.
        readonly property bool here: program && viewer.programShown && viewer.ready && !!viewer.content.decoded && viewer.content.codecName === "Descriptor"
        Component.onCompleted: program = Listeners.any(viewer, "programRequested")
    }

    // The device's path, or the local file's for one from disk.
    readonly property string shownPath: !content ? ""
        : content.devicePath.length > 0 ? content.devicePath : content.localFile
    function openMenu() { moreMenu.popup(moreButton, 0, moreButton.height) }
    // Editing, from the row, a toolbar or a menu. Edit shows the bytes first.
    function startEditing() {
        if (!viewer.ready || viewer.content.size === 0 || viewer.content.readOnlyReason.length > 0)
            return
        viewer.mode = "hex"
        hexPane.startEditing()
    }
    function stopEditing() { hexPane.stopEditing() }
    // Empty when written, else why not - said on the status line, in Hex; or
    // asked, where what another program wrote into the copy would be lost.
    function save() { return own.save(false) }
    QtObject {
        id: own
        function save(over) {
            const problem = over ? viewer.content.saveOver() : viewer.content.save()
            hexPane.saveProblem = viewer.content.otherOnDisk ? "" : problem
            if (viewer.content.otherOnDisk)
                asking.start()
            else if (problem.length > 0)
                viewer.mode = "hex"
            return problem
        }
    }
    // In a turn of its own, for it may be the dialog's own answer that found something newer, and that one closes after it.
    Timer { id: asking; interval: 0; onTriggered: overDialog.open() }
    function askDiscard() { hexPane.askDiscard() }
    // What was done to the device since the last step is not taken back by Undo: said at the first one, which takes nothing back. May still change.
    signal undoNoted(string words)
    // The last step in the file's bytes back, or again by false, and said to a screen reader; false where there is none. For a host that has no UndoRouter.
    // May still change.
    function undo(back) {
        const history = content ? content.history : null
        const noted = back && history ? history.irreversibleNote : ""
        if (noted.length > 0) {
            history.acknowledgeIrreversible()
            undoNoted(noted)
            return true
        }
        if (!history || !(back ? history.canUndo : history.canRedo))
            return false
        const told = (serial, text, undone, note, outcome) => viewer.Accessible.announce(history.sentence(text, undone, note, outcome))
        history.done.connect(told)
        const taken = back ? history.undo() : history.redo()
        history.done.disconnect(told)
        return taken
    }
    // Restore the device's version: asked with how many bytes go back, edits
    // not saved included; one step, so Undo takes it back.
    readonly property bool restorable: changesOffered && !!content && content.hasReference && content.referenceDiffers > 0
    // Bytes edited and not saved, or other than the device's as read: Next
    // and Previous difference (F8, Shift+F8) have somewhere to go.
    readonly property bool differences: !!content && (content.editedBytes > 0 || (content.hasReference && content.referenceDiffers > 0))
    function askRestore() {
        if (viewer.ready && viewer.restorable)
            restoreDialog.open()
    }
    // Paste over the bytes and Replace, from a menu: in Hex, while editing.
    function paste() {
        if (!viewer.ready || !viewer.content.editing)
            return ""
        viewer.mode = "hex"
        return hexPane.paste()
    }
    function openReplace() {
        if (!viewer.ready || !viewer.content.editing)
            return
        viewer.mode = "hex"
        hexPane.openReplace()
    }
    // Find and Go to, from a menu, in the view in front: Find in every view,
    // Go to (an offset, a line) in Hex and Text.
    readonly property bool findable: shownMode.length > 0
    readonly property bool goable: shownMode === "hex" || shownMode === "text"
        || (shownMode === "decoded" && !!decodedView.item && decodedView.item.goable === true)
    function openFind() {
        if (shownMode === "hex")
            hexPane.openFind()
        else if (shownMode === "text")
            textPane.openFind()
        else if (shownMode === "table")
            tablePane.openFind()
        else if (shownMode === "decoded" && decodedView.item && decodedView.item.openFind)
            decodedView.item.openFind()
    }
    function openGoTo() {
        if (shownMode === "hex")
            hexPane.openGoTo()
        else if (shownMode === "text")
            textPane.openGoto()
        else if (shownMode === "decoded" && goable)
            decodedView.item.openGoTo()
    }
    // Next and Previous difference, from a menu: in Hex, where they are drawn.
    function nextDifference(forward) {
        if (!viewer.ready)
            return ""
        viewer.mode = "hex"
        return hexPane.nextDifference(forward)
    }
    // Save a copy as…: what the tab shows, edits not saved included.
    function saveCopy() {
        if (viewer.ready)
            hexPane.saveCopy()
    }
    // "12:04", with the date when not today.
    function timeText(when) {
        if (!when || !(when instanceof Date) || isNaN(when.getTime()))
            return ""
        return when.toDateString() === new Date().toDateString()
               ? when.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
               : when.toLocaleString(Qt.locale(), Locale.ShortFormat)
    }
    // A fingerprint's first four digits, as the designer writes them: "3f2a".
    function fingerprintStart(fingerprint) {
        return String(fingerprint).substring(2, 6).toLowerCase()
    }
    // FL-1f: a descriptor that reads, from a device, whose fingerprint is not
    // the connected device's - the firmware changed, or another device's.
    readonly property bool otherDescriptor: ready && !!content.decoded && content.codecName === "Descriptor"
        && content.devicePath.length > 0 && content.fingerprint.length > 0
        && content.connectedFingerprint.length > 0 && content.fingerprint !== content.connectedFingerprint
    // The device's file changed after its bytes here were read: a write found
    // it so, or the connected device gave another descriptor.
    readonly property bool deviceFileChanged: ready && content.devicePath.length > 0 && content.hasReference
        && (content.deviceChanged || (viewer.deviceConnected && content.referenceFingerprint.length > 0
            && content.connectedFingerprint.length > 0
            && content.referenceFingerprint !== content.connectedFingerprint))
    // How the copy stands with the device's file: "same", "saved",
    // "written", "writtenDiffers", "changed", "unknown", "readOnly", and
    // "device" for the device's own beside a copy; empty for a file from disk.
    readonly property string stateKind: {
        if (!ready || content.devicePath.length === 0)
            return ""
        if (ofDevice)
            return "device"
        if (!content.hasReference)
            return "unknown"
        if (deviceFileChanged)
            return "changed"
        // Written and read back, and not saved since.
        if (content.referenceWritten && !(content.savedAt > content.referenceAt))
            return content.savedDiffers > 0 ? "writtenDiffers" : "written"
        if (content.savedDiffers > 0)
            return "saved"
        if (content.readOnlyReason.length > 0)
            return "readOnly"
        return "same"
    }
    // The designer's words for it.
    readonly property string stateText: {
        if (stateKind.length === 0)
            return ""
        const when = timeText(content.referenceAt)
        const count = content.savedDiffers
        let line = ""
        switch (stateKind) {
        case "device": line = qsTr("The device's file · read %1").arg(timeText(content.savedAt)); break
        case "unknown": line = qsTr("The device's bytes are not known"); break
        case "changed": line = qsTr("! The device's file changed after %1").arg(when); break
        case "written": line = qsTr("Written %1 · read back the same").arg(when); break
        case "writtenDiffers":
            line = count === 1 ? qsTr("Written %1 · 1 byte reads back different").arg(when)
                               : qsTr("Written %1 · %L2 bytes read back different").arg(when).arg(count)
            break
        case "saved":
            line = count === 1 ? qsTr("Changed on this computer · 1 byte differs from the device's")
                               : qsTr("Changed on this computer · %L1 bytes differ from the device's").arg(count)
            break
        case "readOnly":
            line = viewer.readOnlyNote.length > 0 ? qsTr("Read-only · %1").arg(viewer.readOnlyNote) : qsTr("Read-only")
            break
        default: line = qsTr("Same as the device's · read %1").arg(when)
        }
        return viewer.deviceConnected ? line : qsTr("%1 · not connected").arg(line)
    }
    // A change of the state line is news; the first one of a file is not.
    property var announcedContent: null
    property string announcedState: ""
    onStateTextChanged: {
        if (!viewer.content || viewer.retiring)
            return
        if (viewer.announcedContent !== viewer.content) {
            viewer.announcedContent = viewer.content
            viewer.announcedState = viewer.stateText
            return
        }
        if (viewer.stateText.length > 0 && viewer.stateText !== viewer.announcedState && viewer.visible)
            viewer.Accessible.announce(viewer.stateText)
        viewer.announcedState = viewer.stateText
    }
    // Read again from the device loses edits not saved: asked first, then read again.
    function askReload() {
        if (!content || !content.modified || !viewer.reloadAsks) {
            viewer.reloadRequested()
            return
        }
        unsaved.ask([viewer.fileName], function() { return viewer.content.save() },
                    function() { viewer.content.discard() }, function() { viewer.reloadRequested() })
    }
    UnsavedChangesDialog { id: unsaved }
    // Another program, or a download, wrote the copy since it was read here.
    Dialog {
        id: overDialog
        objectName: "saveOverDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.max(280, Math.min(480, (parent ? parent.width : 480) - 32))
        modal: true
        title: qsTr("Replace the %1 on this computer?").arg(viewer.fileName)
        ColumnLayout {
            width: parent.width
            Label {
                objectName: "saveOverWords"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Another program, or a download, wrote it after it was read here. What it wrote would be lost. The file on the device is not changed either way.")
            }
        }
        footer: DialogButtonBox {
            Button {
                objectName: "saveOverReplace"
                text: qsTr("Replace")
                // Not the accepting role, which has the accent: something is lost by it.
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: overDialog.accept()
            }
            Button {
                objectName: "saveOverElsewhere"
                text: qsTr("Save a copy as…")
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    overDialog.close()
                    viewer.saveCopy()
                }
            }
            Button {
                id: overCancel
                objectName: "saveOverCancel"
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onOpened: overCancel.forceActiveFocus(Qt.TabFocusReason)
        onAccepted: own.save(true)
    }
    Dialog {
        id: restoreDialog
        objectName: "restoreDeviceDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.max(280, Math.min(480, (parent ? parent.width : 480) - 32))
        modal: true
        title: qsTr("Restore the device's version?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        property string problem: ""
        ColumnLayout {
            width: parent.width
            spacing: Type.padding
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: !viewer.content ? ""
                      : viewer.content.referenceDiffers === 1
                      ? qsTr("1 byte of this copy goes back to %1, edits not saved included. Undo takes it back. Nothing is written until you save.")
                            .arg(viewer.content.referenceLabel)
                      : qsTr("%L1 bytes of this copy go back to %2, edits not saved included. Undo takes it back. Nothing is written until you save.")
                            .arg(viewer.content.referenceDiffers).arg(viewer.content.referenceLabel)
            }
            Label {
                objectName: "restoreDeviceProblem"
                visible: restoreDialog.problem.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.error
                text: restoreDialog.problem
                Accessible.role: Accessible.AlertMessage
            }
        }
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Restore")
        onOpened: {
            problem = ""
            standardButton(Dialog.Cancel).forceActiveFocus()
        }
        onAccepted: {
            const problem = viewer.content.restoreReference()
            if (problem.length > 0) {
                restoreDialog.problem = problem
                Qt.callLater(restoreDialog.open)
                return
            }
            viewer.mode = "hex"
            hexPane.focusContent()
        }
    }
    // Ctrl+S while the keyboard is anywhere in this viewer - Hex, Text, Table.
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: viewer.visible && viewer.activeFocus && !!viewer.content && viewer.content.modified
        onActivated: viewer.save()
    }

    // The keyboard into the file: the table, the hex rows or the text, or
    // Cancel while it is being read, Read again where it could not be.
    function focusContent() {
        if (reading)
            cancelLink.forceActiveFocus()
        else if (shownMode === "table")
            tablePane.focusContent()
        else if (shownMode === "hex")
            hexPane.focusContent()
        else if (shownMode === "text")
            textPane.focusContent()
        else if (shownMode === "decoded" && decodedView.item)
            decodedView.item.forceActiveFocus()
        else if (problem.length > 0 && reloadable)
            readAgain.forceActiveFocus()
    }

    // The file is there, or cannot be: the keys do not stay on a Cancel that nobody sees.
    onReadingChanged: {
        if (reading) {
            heard.keysOnCancel = false
            return
        }
        if (!heard.keysOnCancel && !cancelLink.activeFocus)
            return
        heard.keysOnCancel = false
        Qt.callLater(() => {
            if (!viewer || viewer.retiring || !viewer.visible)
                return
            viewer.focusContent()
        })
    }

    function offers(name) {
        if (!viewer.content || !viewer.content.loaded)
            return false
        return name === "hex" ? true
             : name === "decoded" ? !!viewer.content.decoded
             : name === "text" ? viewer.content.textual
             : name === "table" ? viewer.content.tabular : false
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            objectName: "fileViewerTopRow"
            // Nothing to hold - one view, the actions elsewhere - takes no room.
            visible: viewer.modeCount > 1 || viewer.editToolsShown || viewer.menuButtonShown
            Layout.fillWidth: true
            Layout.margins: Type.padding
            spacing: Type.tight
            id: topRow
            // What the rest of it needs: the button below stands there only where it takes nobody's place.
            readonly property real taken: {
                let sum = 0
                for (const each of children)
                    if (each !== programButton && each !== spare && each.visible)
                        sum += each.implicitWidth + spacing
                return sum
            }
            // What is left beside the ways to show it and the three dots, which have in their menu what finds no room.
            readonly property real free: {
                let sum = viewer.width - 2 * Type.padding
                for (const each of children)
                    if (![programButton, downloadButton, editTools, writeButton, spare].includes(each) && each.visible)
                        sum -= each.implicitWidth + spacing
                return viewer.menuButtonShown ? sum : Number.POSITIVE_INFINITY
            }
            readonly property real toDownload: viewer.downloadOffered ? downloadButton.implicitWidth + spacing : 0
            readonly property real toWrite: viewer.writeOffered ? writeButton.implicitWidth + spacing : 0

            // The ways this file can be shown; hidden when there is only one.
            ButtonGroup { id: modes }
            Repeater {
                model: [
                    // The codec's name, translated where it was made.
                    { name: "decoded", text: viewer.content ? viewer.content.codecName : "" },
                    { name: "table", text: qsTr("Table") },
                    { name: "text", text: qsTr("Text") },
                    { name: "hex", text: qsTr("Hex") }
                ]
                delegate: Button {
                    required property var modelData
                    objectName: "fileViewerMode_" + modelData.name
                    visible: viewer.modeCount > 1 && viewer.offers(modelData.name)
                    text: modelData.text
                    checkable: true
                    checked: viewer.shownMode === modelData.name
                    flat: !checked
                    ButtonGroup.group: modes
                    onClicked: viewer.mode = modelData.name
                }
            }
            Item { id: spare; Layout.fillWidth: true }
            // Where the row is too short for it, the menu has it.
            Button {
                id: programButton
                objectName: "fileViewerProgram"
                visible: heard.here && viewer.width - 2 * Type.padding >= topRow.taken + implicitWidth
                text: qsTr("Your own Qt program…")
                onClicked: viewer.programRequested(viewer.content.localFile)
            }
            IconToolButton {
                id: downloadButton
                objectName: "fileViewerDownload"
                visible: viewer.downloadOffered && topRow.free >= topRow.toDownload
                iconName: "download"
                text: qsTr("Download %1…").arg(viewer.fileName)
                shortcutText: viewer.edited ? "" : qsTr("Ctrl+S")
                disabledReason: qsTr("not connected")
                enabled: viewer.reloadable
                onClicked: viewer.downloadRequested()
            }
            // Editing the bytes, as pictograms, unless the host has them on
            // its own toolbar. In the menu, where the row is too short.
            FileEditTools {
                id: editTools
                objectName: "fileViewerEditTools"
                visible: viewer.editToolsShown && topRow.free >= topRow.toDownload + topRow.toWrite + implicitWidth
                viewer: viewer
                writing: viewer.ready && viewer.content.writing
                writeOffered: false
            }
            IconToolButton {
                id: writeButton
                objectName: "fileViewerWrite"
                visible: viewer.writeOffered && topRow.free >= topRow.toDownload + topRow.toWrite
                iconName: "upload"
                readonly property bool runs: viewer.ready && viewer.content.writing
                text: runs ? qsTr("Writing %1 to the device").arg(viewer.fileName) : qsTr("Write %1 to the device…").arg(viewer.fileName)
                disabledReason: runs ? "" : viewer.writeBlocked
                enabled: viewer.ready && !runs && viewer.writeBlocked.length === 0
                onClicked: viewer.writeRequested()
            }
            // The file's actions, as the tab's menu has them.
            ToolButton {
                id: moreButton
                objectName: "fileViewerMore"
                visible: viewer.menuButtonShown
                flat: true
                implicitWidth: Type.controlHeight
                implicitHeight: Type.controlHeight
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                font.pointSize: Type.body * 1.25
                text: qsTr("⋯")
                Accessible.name: qsTr("More actions")
                Accessible.description: viewer.fileName
                // As the pictograms beside it, in every style.
                background: Rectangle {
                    radius: Type.radius
                    color: moreButton.down ? Theme.statePressed : moreButton.hovered ? Theme.stateHover : "transparent"
                    border.width: moreButton.visualFocus ? 2 : 0
                    border.color: Theme.focusRing
                }
                ToolTip.visible: hovered || visualFocus
                ToolTip.text: qsTr("More actions")
                onClicked: viewer.openMenu()
            }
        }

        Menu {
            id: moreMenu
            objectName: "fileViewerMenu"
            // Asked for once it has closed: it gives the keys away as it goes, also those that a dialog has by then.
            property bool earlier: false
            onAboutToShow: {
                earlier = false
                viewer.menuOpening()
            }
            onClosed: {
                if (earlier)
                    viewer.earlierRequested()
                earlier = false
            }
            MenuItem {
                objectName: "fileViewerDownloadItem"
                visible: viewer.downloadOffered
                height: visible ? implicitHeight : 0
                text: (viewer.edited ? qsTr("&Download…%1") : qsTr("&Download…%1\tCtrl+S")).arg(viewer.reloadable ? "" : qsTr(" (not connected)"))
                enabled: viewer.reloadable
                onTriggered: viewer.downloadRequested()
            }
            // What the row has no room for.
            MenuItem {
                objectName: "fileViewerEditItem"
                visible: viewer.editToolsShown && !editTools.visible
                height: visible ? implicitHeight : 0
                readonly property bool edits: viewer.ready && viewer.content.editing
                text: edits ? qsTr("Stop &editing") : viewer.ready && viewer.content.readOnlyReason.length > 0 ? qsTr("&Edit the bytes (read-only)") : qsTr("&Edit the bytes")
                enabled: viewer.ready && viewer.content.size > 0 && !viewer.content.writing && viewer.content.readOnlyReason.length === 0
                onTriggered: edits ? viewer.stopEditing() : viewer.startEditing()
            }
            MenuItem {
                objectName: "fileViewerSaveItem"
                visible: viewer.editToolsShown && !editTools.visible
                height: visible ? implicitHeight : 0
                text: viewer.edited ? qsTr("&Save the changes\tCtrl+S") : qsTr("&Save the changes")
                enabled: viewer.ready && viewer.content.modified && !viewer.content.writing
                onTriggered: viewer.save()
            }
            MenuItem {
                objectName: "fileViewerUndoItem"
                visible: viewer.undoOffered && viewer.ready && viewer.content.history.count > 0
                height: visible ? implicitHeight : 0
                text: qsTr("&Undo\tCtrl+Z")
                enabled: visible && viewer.content.history.canUndo
                onTriggered: viewer.undo(true)
            }
            MenuItem {
                objectName: "fileViewerRedoItem"
                visible: viewer.undoOffered && viewer.ready && viewer.content.history.count > 0
                height: visible ? implicitHeight : 0
                text: qsTr("Red&o\tCtrl+Y")
                enabled: visible && viewer.content.history.canRedo
                onTriggered: viewer.undo(false)
            }
            MenuItem {
                objectName: "fileViewerReload"
                // A device's file only; a file from disk has nothing to read again.
                visible: !!viewer.content && viewer.content.devicePath.length > 0
                height: visible ? implicitHeight : 0
                text: qsTr("&Read again from the device%1\tCtrl+R").arg(viewer.reloadable ? "" : qsTr(" (not connected)"))
                enabled: viewer.reloadable && !viewer.reading
                onTriggered: viewer.askReload()
            }
            MenuItem {
                objectName: "fileViewerWriteItem"
                visible: viewer.writeOffered
                height: visible ? implicitHeight : 0
                text: qsTr("&Write to the device…")
                enabled: viewer.ready && !viewer.content.writing && viewer.writeBlocked.length === 0
                onTriggered: viewer.writeRequested()
            }
            MenuItem {
                objectName: "fileViewerRestore"
                visible: viewer.restorable
                height: visible ? implicitHeight : 0
                text: qsTr("Res&tore the device's version…")
                onTriggered: viewer.askRestore()
            }
            MenuItem {
                objectName: "hexDiscard"
                visible: !!viewer.content && viewer.content.modified
                height: visible ? implicitHeight : 0
                text: qsTr("D&iscard the changes…")
                onTriggered: viewer.askDiscard()
            }
            MenuItem {
                objectName: "fileViewerEarlier"
                visible: viewer.earlierOffered
                height: visible ? implicitHeight : 0
                text: qsTr("Earlier versio&ns…")
                onTriggered: moreMenu.visible ? moreMenu.earlier = true : viewer.earlierRequested()
            }
            MenuItem {
                objectName: "fileViewerProgramItem"
                visible: heard.here
                height: visible ? implicitHeight : 0
                text: qsTr("Your own &Qt program…")
                onTriggered: viewer.programRequested(viewer.content.localFile)
            }
            MenuItem {
                objectName: "fileViewerSaveAs"
                // What the tab shows, edits not saved included.
                visible: viewer.changesOffered || viewer.ownBytes
                height: visible ? implicitHeight : 0
                text: viewer.changesOffered ? qsTr("Save a cop&y as…\tCtrl+Shift+S") : qsTr("Sa&ve what is shown as…\tCtrl+Shift+S")
                enabled: viewer.ready
                onTriggered: viewer.saveCopy()
            }
            MenuSeparator {}
            MenuItem {
                objectName: "fileViewerCopyPath"
                text: qsTr("Copy &path\tAlt+Shift+C")
                enabled: viewer.shownPath.length > 0
                onTriggered: Clipboard.setText(viewer.shownPath)
            }
            MenuItem {
                objectName: "fileViewerShow"
                text: qsTr("Show in &folder\tAlt+Shift+R")
                enabled: viewer.ready
                onTriggered: viewer.showInFolderRequested(viewer.content.localFile)
            }
            MenuItem {
                objectName: "fileViewerExternal"
                text: qsTr("Open in another pro&gram")
                enabled: viewer.ready
                onTriggered: viewer.openExternallyRequested(viewer.content.localFile)
            }
            MenuSeparator {}
            // The view's own options.
            MenuItem {
                objectName: "fileViewerWrap"
                visible: viewer.shownMode === "text"
                height: visible ? implicitHeight : 0
                text: qsTr("Wrap &lines\tAlt+Z")
                checkable: true
                checked: textPane.wrap
                onTriggered: textPane.wrap = checked
            }
            MenuSeparator {
                visible: viewer.shownMode === "text"
                height: visible ? implicitHeight : 0
            }
            MenuItem {
                objectName: "fileViewerClose"
                text: qsTr("&Close\tCtrl+W")
                onTriggered: viewer.closeRequested()
            }
        }

        // While the device's file is read: what, how far, and a way out.
        Item {
            objectName: "fileViewerReading"
            visible: viewer.reading
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height / 3 - height / 2
                width: Math.min(320, parent.width - 32)
                spacing: Type.padding

                Label {
                    objectName: "fileViewerReadingName"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: Theme.textSecondary
                    text: !viewer.reading ? "" : viewer.waitingWords.length > 0 ? viewer.waitingWords
                        : viewer.waitingFor.length > 0 ? qsTr("Waiting for %1").arg(viewer.waitingFor) : qsTr("Reading %1…").arg(viewer.fileName)
                }
                ProgressLine {
                    // Nothing moves while it waits.
                    visible: viewer.waitingFor.length === 0 && viewer.waitingWords.length === 0
                    Layout.fillWidth: true
                    thickness: 6
                    progress: viewer.reading ? viewer.content.progress : -1
                    running: viewer.reading
                    description: qsTr("Reading %1").arg(viewer.fileName)
                    valueText: viewer.reading ? viewer.content.figures : ""
                }
                // How far, how fast and how long still; of one that waits, what comes then.
                Label {
                    objectName: "fileViewerFigures"
                    visible: text.length > 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                    text: !viewer.reading ? ""
                        : viewer.waitingFor.length > 0 || viewer.waitingWords.length > 0 ? qsTr("Then %1 is read.").arg(viewer.fileName) : viewer.content.figures
                }
                LinkButton {
                    id: cancelLink
                    onActiveFocusChanged: {
                        if (activeFocus)
                            heard.keysOnCancel = true
                        else if (visible)
                            heard.keysOnCancel = false
                    }
                    objectName: "fileViewerCancel"
                    Layout.alignment: Qt.AlignHCenter
                    tint: Theme.textSecondary
                    text: qsTr("Cancel")
                    onClicked: viewer.cancelRequested()
                }
            }
        }

        // The read failed, or the copy could not be read: why, and a way back.
        RowLayout {
            objectName: "fileViewerError"
            visible: !viewer.reading && viewer.problem.length > 0
            Layout.fillWidth: true
            Layout.margins: Type.padding
            spacing: Type.padding

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.error
                text: qsTr("! %1").arg(viewer.problem.charAt(0).toUpperCase() + viewer.problem.substring(1))
            }
            LinkButton {
                id: readAgain
                objectName: "fileViewerReadAgain"
                visible: viewer.reloadable
                tint: Theme.errorLink
                text: qsTr("Read again")
                onClicked: viewer.askReload()
            }
        }

        // A codec took the file for its own but could not read it: the file is
        // shown as text or hex, and this says why - then the ways back to a
        // copy that reads: the device's bytes as read, or the device's file now.
        ColumnLayout {
            objectName: "fileViewerCodecProblemBar"
            visible: viewer.codecFailed
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            spacing: Type.tight
            Label {
                id: codecProblem
                objectName: "fileViewerCodecProblem"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.warning
                text: viewer.codecFailed ? viewer.content.codecProblem : ""
            }
            Flow {
                visible: viewer.restorable || viewer.reloadable
                Layout.fillWidth: true
                spacing: Type.groupSpacing
                LinkButton {
                    id: restoreLink
                    objectName: "fileViewerCodecRestore"
                    visible: viewer.restorable
                    text: qsTr("Restore the device's version")
                    onClicked: viewer.askRestore()
                }
                LinkButton {
                    id: readAgainLink
                    objectName: "fileViewerCodecReadAgain"
                    visible: viewer.reloadable
                    text: qsTr("Read again from the device")
                    onClicked: viewer.askReload()
                }
            }
        }

        // FL-1f: a descriptor that is not the connected device's - its
        // firmware changed since this copy was read, or it is another
        // device's - says so over its view, with the way to the device's own.
        ColumnLayout {
            objectName: "fileViewerOtherDescriptorBar"
            visible: viewer.otherDescriptor
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            spacing: Type.tight
            Label {
                objectName: "fileViewerOtherDescriptor"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.warning
                text: viewer.otherDescriptor
                      ? qsTr("This descriptor is not the connected device's (%1… against %2…)")
                            .arg(viewer.fingerprintStart(viewer.content.fingerprint))
                            .arg(viewer.fingerprintStart(viewer.content.connectedFingerprint))
                      : ""
                Accessible.role: Accessible.AlertMessage
                HoverHandler { id: otherHover }
                ToolTip.visible: otherHover.hovered && viewer.otherDescriptor
                ToolTip.text: viewer.otherDescriptor
                              ? qsTr("This file's fingerprint is %1; the connected device's is %2.")
                                    .arg(viewer.content.fingerprint).arg(viewer.content.connectedFingerprint)
                              : ""
            }
            LinkButton {
                objectName: "fileViewerOtherDescriptorReadAgain"
                visible: viewer.reloadable
                text: qsTr("Read again from the device")
                onClicked: viewer.askReload()
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: viewer.ready
            currentIndex: viewer.shownMode === "table" ? 0 : viewer.shownMode === "text" ? 1
                        : viewer.shownMode === "decoded" ? 3 : 2

            // Table: the CSV's rows under its headings - sorted, filtered, searched.
            TablePane {
                id: tablePane
                content: viewer.content
            }

            // Text: numbered lines, Find, Go to line, wrap.
            TextPane {
                id: textPane
                content: viewer.content
            }

            // Hex: the painted grid, its bars, the status line and the inspector.
            HexPane {
                id: hexPane
                content: viewer.content
                restoreOffered: viewer.changesOffered
                editOffered: viewer.changesOffered || viewer.editToolsShown
                onCopySaved: localFile => viewer.copySaved(localFile)
                // A copy that could not be saved says why in Hex.
                onCopyProblem: viewer.mode = "hex"
                inspectorActive: !viewer.retiring
                // A codec's parts of the file, tinted and named in the hex view;
                // bound to the model's own property, which says when they change.
                regions: viewer.content && viewer.content.decoded && viewer.content.decoded.regions
                         ? viewer.content.decoded.regions : []
            }

            // The codec's own view of its model, given as "decoded", and the
            // file as "content" (a view that reads it again uses its `live`).
            Loader {
                id: decodedView
                objectName: "fileViewerDecoded"
                // Keep active at its default true. setActive(false) clears a
                // loaded item's context BEFORE activeChanged; cleanup there
                // would already be too late. Source lifetime is owned below.
                property bool replacing: false
                Component.onCompleted: load()
                Connections {
                    target: viewer
                    function onShownModeChanged() { decodedView.load() }
                    function onContentChanged() {
                        if (viewer.content && viewer.content.retiring !== true)
                            viewer.retiring = false
                        decodedView.load()
                    }
                }
                Connections {
                    target: viewer.content
                    ignoreUnknownSignals: true
                    function onChanged() { decodedView.load() }
                    function onRetiringChanged() {
                        if (viewer.content && viewer.content.retiring === true)
                            viewer.prepareForUnload()
                    }
                }
                // A codec's view takes these only if it declares them.
                Binding {
                    target: decodedView.item
                    property: "endpointsShown"
                    value: viewer.endpointsShown
                    when: !!decodedView.item && decodedView.item.endpointsShown !== undefined
                    restoreMode: Binding.RestoreNone
                }
                Binding {
                    target: decodedView.item
                    property: "endpointsAway"
                    when: !!decodedView.item && decodedView.item.endpointsAway !== undefined
                    restoreMode: Binding.RestoreNone
                    // Why the device cannot be asked about this file's endpoints now.
                    value: viewer.content && viewer.content.decoded && viewer.content.decoded.binding === "other"
                           ? qsTr("another firmware's map")
                           : viewer.otherDescriptor ? qsTr("another firmware's descriptor")
                           : !viewer.deviceConnected ? qsTr("not connected") : ""
                }
                Connections {
                    target: decodedView.item
                    ignoreUnknownSignals: true
                    function onEndpointRequested(path, place) { viewer.endpointRequested(path, place) }
                }
                function prepareItem() {
                    if (item && typeof item.prepareForUnload === "function")
                        item.prepareForUnload()
                }
                function load() {
                    if (replacing || viewer.retiring)
                        return
                    const wanted = viewer.shownMode === "decoded" && !!viewer.content && !!viewer.content.decoded
                    if (wanted && item && item.decoded === viewer.content.decoded && item.content === viewer.content)
                        return
                    replacing = true
                    try {
                        prepareItem()
                        // prepare may notify the owner; re-read the current
                        // target rather than carrying a borrowed model across it.
                        if (viewer.retiring || viewer.shownMode !== "decoded" || !viewer.content || !viewer.content.decoded)
                            setSource("")
                        else
                            setSource(viewer.content.codecView, { decoded: viewer.content.decoded, content: viewer.content })
                    } finally {
                        replacing = false
                    }
                }
            }
        }

        // What could not be read is said at the top, not somewhere on the page.
        Item { visible: !viewer.ready && !viewer.reading; Layout.fillHeight: true }

        // How the copy stands with the device's file (the state line), then
        // how big, what it is, and where it came from.
        RowLayout {
            id: footer
            objectName: "fileViewerFooter"
            visible: viewer.ready && !viewer.low
            Layout.fillWidth: true
            Layout.margins: Type.padding
            spacing: 0
            // The path is the device's text: it goes in last, under the highest number.
            readonly property string facts: !viewer.ready ? ""
                : qsTr("%1 · %2 · %3").arg(viewer.content.sizeText).arg(viewer.content.format)
                    .arg(viewer.content.devicePath.length > 0 ? viewer.content.devicePath : viewer.content.localFile)
            // The whole line, as a screen reader and a check read it.
            readonly property string text: viewer.stateText.length > 0
                ? qsTr("%1 · %2").arg(viewer.stateText).arg(facts) : facts
            // On hover: where the copy is, and the times.
            readonly property string details: {
                if (!viewer.ready)
                    return ""
                const lines = [qsTr("On this computer: %1").arg(viewer.content.localFile)]
                if (viewer.content.devicePath.length > 0)
                    lines.push(qsTr("On the device: %1").arg(viewer.content.devicePath))
                const read = viewer.timeText(viewer.ofDevice ? viewer.content.savedAt : viewer.content.referenceAt)
                if (viewer.ofDevice)
                    lines.push(qsTr("Read from the device: %1").arg(read))
                else if (viewer.content.hasReference && read.length > 0)
                    lines.push(viewer.content.referenceWritten ? qsTr("Written to the device and read back: %1").arg(read)
                                                               : qsTr("Read from the device: %1").arg(read))
                const saved = viewer.timeText(viewer.content.savedAt)
                if (saved.length > 0 && !viewer.ofDevice)
                    lines.push(qsTr("Saved on this computer: %1").arg(saved))
                return lines.join("\n")
            }
            Label {
                objectName: "fileViewerState"
                visible: viewer.stateText.length > 0
                // Whole while it fits: the size, format and path give way first.
                readonly property real fits: Math.min(Math.ceil(implicitWidth),
                                                      Math.max(0, viewer.width - 2 * Type.padding))
                Layout.minimumWidth: fits
                Layout.preferredWidth: fits
                Layout.maximumWidth: fits
                elide: Text.ElideRight
                font.pointSize: Type.caption
                // A change on the device or a read-back that differs is a
                // warning; bytes saved differently the device's layer's info
                // colour; not known stays quiet.
                color: viewer.stateKind === "changed" || viewer.stateKind === "writtenDiffers" ? Theme.warning
                     : viewer.stateKind === "saved" ? Theme.info
                     : viewer.stateKind === "unknown" ? Theme.textMuted : Theme.textSecondary
                text: qsTr("%1 · ").arg(viewer.stateText)
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideMiddle
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: footer.facts
            }
            HoverHandler { id: footerHover }
            ToolTip.visible: footerHover.hovered && footer.details.length > 0
            ToolTip.text: footer.details
            Accessible.role: Accessible.StaticText
            Accessible.name: footer.text
            Accessible.description: footer.details
        }
    }
}
