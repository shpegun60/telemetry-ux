// The device's file, saved where the person says: one asks for its place and name, several for a folder. It begins at the
// documents, then where the last one went. MIT.
import QtQuick
import QtQuick.Dialogs
import Telemetry
import "FilesPanels.js" as Panels

Item {
    id: download
    visible: false
    property TelemetryFiles files: null
    // Not begun: why, and what tries it again, or null.
    signal refused(string words, string link, var again)
    signal begun()

    // Each as the list has it, { path, readable, sizeKnown }.
    function ask(selection) {
        const some = selection.filter(file => !file.sizeKnown || file.readable).map(file => file.path)
        if (some.length === 0 || !files)
            return
        own.paths = some
        own.called = files.called(some[0])
        own.from = files
        own.number = files.connectionNumber
        if (some.length === 1) {
            // The device's own name, but for what this computer does not take in one.
            const name = Panels.nameOf(files.transfers.localPathFor("/a", some[0]))
            one.currentFolder = files.saveFolder
            one.selectedFile = files.saveFolder + "/" + encodeURIComponent(name)
            one.open()
        } else {
            several.currentFolder = files.saveFolder
            several.open()
        }
    }
    QtObject {
        id: own
        property var paths: []
        property string called: ""
        // Whose they are, and over which of its connections: the desktop's window may be answered on another one,
        // or on none, or with another session's files under the panel. Each counts its connections for itself.
        property TelemetryFiles from: null
        property int number: 0
        function still() {
            const now = download.files
            if (now && now === from && now.connectionNumber === number)
                return true
            const what = paths.length === 1 ? called : qsTr("%L1 device files").arg(paths.length)
            download.refused(!now || now.connectionNumber === 0
                             ? qsTr("%1 not downloaded: the connection has ended. Connect and choose again.").arg(what)
                             : qsTr("%1 not downloaded: the connection is another one now. Choose again.").arg(what), "", null)
            return false
        }
        function again() {
            if (still())
                download.ask(paths.map(path => ({ path: path, sizeKnown: false })))
        }
        function save(place, folder, begin) {
            if (!still())
                return
            // Saved there it would take the place of somebody's changed copy.
            if (download.files.amongCopies(download.files.transfers.localFileOf(folder) + "/file"))
                download.refused(qsTr("Not saved: that folder holds this program's own copies."), qsTr("Choose another…"), again)
            else if (!begin())
                download.refused(download.files.problem, "", null)
            else {
                download.files.saveFolder = folder
                download.begun()
            }
        }
    }
    FileDialog {
        id: one
        objectName: "filesSaveOne"
        title: own.paths.length > 0 ? qsTr("Download %1").arg(own.called) : ""
        fileMode: FileDialog.SaveFile
        onAccepted: own.save(selectedFile, String(selectedFile).replace(/\/[^\/]*$/, ""), () => download.files.download(own.paths[0], selectedFile))
    }
    FolderDialog {
        id: several
        objectName: "filesSaveSeveral"
        title: qsTr("Download %L1 files into a folder").arg(own.paths.length)
        onAccepted: own.save(selectedFolder, selectedFolder, () => download.files.downloadInto(own.paths, selectedFolder))
    }
}
