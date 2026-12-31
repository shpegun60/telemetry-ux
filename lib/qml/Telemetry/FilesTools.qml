// The list's two tools. Download takes what is chosen in the list, and says it by its name. MIT.
import QtQuick
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Row {
    id: tools
    property DeviceFilesPanel view: null
    readonly property var list: view ? view.files : null
    readonly property int readable: list ? list.selectedReadable : 0
    // Another one may be chosen and it is still one: asked again at every change of the choice.
    readonly property string one: { void (list && list.selectedCount); return readable === 1 ? Panels.nameOf(list.selectedFiles()[0].path) : "" }
    IconToolButton {
        objectName: "filesDownload"
        iconName: "download"
        text: tools.readable > 1 ? qsTr("Download %L1 files…").arg(tools.readable)
            : tools.readable === 1 ? qsTr("Download %1…").arg(tools.one) : qsTr("Download…")
        shortcutText: qsTr("Ctrl+S")
        disabledReason: !tools.list || !tools.list.available ? qsTr("not connected")
                      : tools.list.selectedCount > 0 ? qsTr("the device does not let it be read") : qsTr("choose a file first")
        enabled: tools.readable > 0
        onClicked: tools.view.download()
    }
    IconToolButton {
        objectName: "filesRefresh"
        iconName: "refresh"
        text: qsTr("Read the list again")
        shortcutText: qsTr("Ctrl+R")
        disabledReason: !tools.list || !tools.list.available ? qsTr("not connected") : qsTr("it is being read")
        enabled: !!tools.list && tools.list.available && !tools.list.loading
        onClicked: tools.list.refresh()
    }
}
