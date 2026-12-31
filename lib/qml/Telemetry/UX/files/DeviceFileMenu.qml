// The Device files tree's context menu, as in a file explorer: on a file,
// Open first (in bold, the double-click), Open with, Download, Copy path and
// name, Add to or Remove from the selection, Properties; on a folder, on a
// selection, and on empty space its own items. A disabled item keeps its text
// and says why in brackets; one this kind does not have is not offered
// (RowMenuItem). MIT.
//
// The panel sets `kind` ("file", "folder", "selection", "empty") and `file`
// (the model's fileAt(index), or the folder's path) before popup().
import QtQuick
import QtQuick.Controls

RowMenu {
    id: menu
    objectName: "deviceFileMenu"
    letters: true
    hasProperties: kind === "file"
    propertiesName: "deviceFileMenuProperties"
    onPropertiesRequested: panel.showProperties(index)

    required property var panel
    property string kind: "file"
    property var file: ({})
    property var index
    readonly property var files: panel.files
    readonly property bool connected: files.available
    readonly property bool readable: kind === "file" && file.readable !== false
    readonly property string why: !connected ? qsTr(" (not connected)") : !readable ? qsTr(" (not readable)") : ""
    readonly property bool csv: kind === "file" && String(file.path || "").toLowerCase().endsWith(".csv")

    // On a file.
    RowMenuItem {
        objectName: "deviceFileMenuOpen"
        offered: menu.kind === "file" && menu.panel.openable
        text: qsTr("&Open%1\tEnter").arg(menu.why)
        font.bold: true
        able: menu.kind === "file" && menu.connected && menu.readable
        onTriggered: menu.panel.openRequested(menu.file)
    }
    Menu {
        id: openWith
        objectName: "deviceFileMenuOpenWith"
        readonly property bool offered: menu.kind === "file" && menu.panel.openable
        title: qsTr("Open &with")
        enabled: menu.kind === "file" && menu.connected && menu.readable
        RowMenuItem {
            objectName: "deviceFileMenuOpenTable"
            offered: menu.csv
            able: menu.csv
            text: qsTr("&Table")
            onTriggered: menu.panel.openWithRequested(menu.file, "table")
        }
        MenuItem {
            objectName: "deviceFileMenuOpenText"
            text: qsTr("Te&xt")
            onTriggered: menu.panel.openWithRequested(menu.file, "text")
        }
        MenuItem {
            objectName: "deviceFileMenuOpenHex"
            text: qsTr("&Hex")
            onTriggered: menu.panel.openWithRequested(menu.file, "hex")
        }
        MenuSeparator {}
        MenuItem {
            objectName: "deviceFileMenuOpenExternal"
            text: qsTr("&Another program")
            onTriggered: menu.panel.openWithRequested(menu.file, "external")
        }
    }
    RowMenuSeparator {}
    RowMenuItem {
        objectName: "deviceFileMenuDownload"
        offered: menu.kind === "file"
        text: qsTr("&Download…%1\tCtrl+S").arg(menu.why)
        // What a double click does where nothing is opened.
        font.bold: !menu.panel.openable
        able: menu.kind === "file" && menu.connected && menu.readable
        onTriggered: menu.panel.downloadRequested([menu.file])
    }
    // What the device says of itself: a program of one's own is made from it, by a host that can.
    RowMenuItem {
        objectName: "deviceFileMenuProgram"
        offered: menu.kind === "file" && menu.file.path === "/telemetry/descriptor.bin" && Listeners.any(menu.panel, "programRequested")
        text: qsTr("Your own &Qt program…%1").arg(menu.why)
        able: offered && menu.connected && menu.readable
        onTriggered: menu.panel.programRequested(menu.file)
    }

    // On a folder.
    RowMenuItem {
        objectName: "deviceFileMenuExpand"
        offered: menu.kind === "folder"
        text: menu.panel.isExpanded(menu.index) ? qsTr("&Collapse\t←") : qsTr("&Expand\t→")
        able: menu.kind === "folder"
        onTriggered: menu.panel.toggleFolder(menu.index)
    }
    RowMenuSeparator {}
    RowMenuItem {
        objectName: "deviceFileMenuDownloadFolder"
        offered: menu.kind === "folder"
        readonly property var inside: menu.kind === "folder" && menu.index && menu.index.valid ? menu.files.filesUnder(menu.index) : []
        // With files chosen the key takes those.
        text: qsTr("&Download folder…%1").arg(inside.length === 0 ? qsTr(" (no readable files)") : "")
              + (menu.files.selectedCount === 0 ? "\t" + qsTr("Ctrl+S") : "")
        able: menu.connected && inside.length > 0
        onTriggered: menu.panel.downloadRequested(inside)
    }
    RowMenuItem {
        objectName: "deviceFileMenuSelectFolder"
        offered: menu.kind === "folder"
        // The device's name, its & a letter rather than an access key.
        text: qsTr("&Select the files in %1\tSpace").arg(
                  menu.kind === "folder" && menu.index && menu.index.valid
                      ? String(menu.files.data(menu.index, Qt.DisplayRole)).replace(/&/g, "&&") : "")
        able: menu.kind === "folder" && !!menu.index && menu.index.valid
        onTriggered: {
            if (menu.index && menu.index.valid)
                menu.files.select(menu.index, true)
        }
    }

    // On a selection of two or more.
    RowMenuItem {
        objectName: "deviceFileMenuDownloadSelected"
        offered: menu.kind === "selection"
        readonly property int readable: menu.files.selectedReadable
        readonly property int skipped: menu.files.selectedCount - readable
        text: (skipped > 0 ? qsTr("&Download %n selected files… (%1 can't be read)\tCtrl+S", "", readable).arg(skipped)
                           : qsTr("&Download %n selected files…\tCtrl+S", "", readable))
        able: menu.kind === "selection" && menu.connected && readable > 0
        onTriggered: menu.panel.download()
    }
    RowMenuItem {
        objectName: "deviceFileMenuSelectNone"
        offered: menu.kind === "selection" || menu.kind === "empty"
        text: qsTr("Select &none\tEsc")
        able: (menu.kind === "selection" || menu.kind === "empty") && menu.files.selectedCount > 0
        onTriggered: menu.files.clearSelection()
    }

    // On empty space below the rows.
    RowMenuItem {
        objectName: "deviceFileMenuRefresh"
        offered: menu.kind === "empty"
        text: qsTr("&Refresh\tCtrl+R")
        able: menu.kind === "empty" && menu.connected && !menu.files.loading
        onTriggered: menu.files.refresh()
    }
    RowMenuItem {
        objectName: "deviceFileMenuDownloadAll"
        offered: menu.kind === "empty"
        readonly property var everything: menu.kind === "empty" ? menu.panel.allReadable() : []
        text: qsTr("Download &all…") + (everything.length === 0 ? qsTr(" (no readable files)") : "")
        able: menu.kind === "empty" && menu.connected && everything.length > 0
        onTriggered: menu.panel.downloadRequested(everything)
    }
    RowMenuItem {
        objectName: "deviceFileMenuSelectAll"
        offered: menu.kind === "empty"
        text: qsTr("Select &all files\tCtrl+A")
        able: menu.kind === "empty"
        onTriggered: menu.panel.selectEverything()
    }

    // Copy, on a file, a folder or a selection.
    RowMenuSeparator {}
    RowMenuItem {
        objectName: "deviceFileMenuCopyPath"
        offered: menu.kind !== "empty"
        text: menu.kind === "selection" ? qsTr("Copy &paths\tAlt+Shift+C") : qsTr("Copy &path\tAlt+Shift+C")
        able: menu.kind !== "empty"
        onTriggered: menu.panel.copyPaths(menu.kind, menu.file)
    }
    RowMenuItem {
        objectName: "deviceFileMenuCopyName"
        offered: menu.kind === "file"
        text: qsTr("Copy &name")
        able: menu.kind === "file"
        onTriggered: Clipboard.setText(menu.file.name)
    }

    // In or out of the selection, and Properties, on a file.
    RowMenuSeparator {}
    RowMenuItem {
        objectName: "deviceFileMenuSelect"
        offered: menu.kind === "file"
        readonly property bool selected: menu.kind === "file" && !!menu.index && menu.index.valid
                                         && menu.files.selectedCount >= 0 && menu.files.isSelected(menu.index)
        text: selected ? qsTr("&Remove from the selection\tCtrl+Space") : qsTr("&Add to the selection\tCtrl+Space")
        able: menu.kind === "file" && !!menu.index && menu.index.valid
        onTriggered: {
            if (menu.index && menu.index.valid)
                menu.files.toggleSelected(menu.index)
        }
    }

    onClosed: menu.panel.returnFocus()
}
