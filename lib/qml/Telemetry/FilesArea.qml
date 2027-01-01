// The device's list with what it says of itself and what is downloaded under it: in TelemetryFilesPanel, and in the first
// tab of TelemetryFilesTabs where no list is on show. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

FocusScope {
    id: area
    property TelemetryFiles files: null
    // A file opens: there are tabs for it, and a place for its copy.
    property bool opens: false
    readonly property alias view: view
    // The keys into the list.
    function enter() {
        area.forceActiveFocus(Qt.TabFocusReason)
        view.returnFocus()
    }
    // Red is for a failure; a place that is not to be used is a word and another try.
    function say(words, link, action) { notice.say(words, link, action, { failed: !action }) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PanelNotice {
            id: notice
            objectName: "filesNotice"
            visible: said.length > 0
            Layout.fillWidth: true
        }
        DeviceFilesPanel {
            id: view
            objectName: "filesList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            files: area.files.list
            transfers: area.files.transfers
            headerShown: false
            transfersShown: false
            quiet: true
            accessOffered: area.files.writes
            openable: area.opens
            onDownloadRequested: selection => {
                notice.close()
                download.ask(selection)
            }
            onOpenRequested: file => own.open(file.path, "")
            onOpenWithRequested: (file, view) => own.open(file.path, view)
        }
        DeviceTransfersPanel {
            objectName: "filesTransfers"
            transfers: area.files.transfers
            // What is opened says how far it is in its own tab.
            openingsShown: false
            visible: shown > 0
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            // The list keeps its last four rows, and this one of its own.
            Layout.maximumHeight: Math.max(2 * Type.rowHeight, area.height - 5 * Type.rowHeight)
            onShowInFolderRequested: place => own.showInFolder(place)
            // Nothing goes to the device by a press here: it is asked about like the first one.
            onWriteAgainRequested: id => {
                notice.close()
                if (!area.files.writeAgain(id))
                    area.say(area.files.problem, "", null)
            }
        }
    }
    QtObject {
        id: own
        function open(path, view) {
            notice.close()
            if (!area.files.open(path, view))
                area.say(area.files.problem, "", null)
        }
        function showInFolder(place) {
            Qt.openUrlExternally(String(area.files.transfers.urlOfLocalFile(place)).replace(/\/[^\/]*$/, ""))
        }
    }
    FilesDownload {
        id: download
        files: area.files
        onRefused: (words, link, again) => area.say(words, link, again)
    }
    // Where there are tabs, they say it.
    Connections {
        target: area.files
        function onRefused(why, copy) {
            if (!area.opens)
                area.say(why, "", null)
        }
    }
    Connections {
        target: area.files ? area.files.transfers : null
        function onFinished(row, state, result) {
            // DeviceFileTransfers' NameRole and OpeningRole, Saved, Failed and Written, as numbers.
            const model = area.files.transfers, at = model.index(row, 0)
            if (!area.visible || model.data(at, Qt.UserRole + 11))
                return
            const name = model.data(at, Qt.UserRole + 1)
            if (state === 2)
                area.Accessible.announce(qsTr("%1 saved").arg(name))
            else if (state === 6)
                area.Accessible.announce(qsTr("%1: %2").arg(name).arg(result))
            else if (state === 4)
                area.Accessible.announce(qsTr("%1: %2").arg(name).arg(result))
        }
    }
}
