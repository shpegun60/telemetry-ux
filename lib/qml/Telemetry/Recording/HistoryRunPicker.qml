// Which run of a recording is shown, "Today 22:26", and in its popup every run of it,
// newest first - its span, or "now · Recording" while it is written - with the file's
// path, Copy path and Show in folder at its foot. Above the runs, once there are two,
// All runs shows every run one after another on the time of day (TR-4). The Telemetry
// Client's Trend has had it since TR-2; the names of its objects are from there. MIT.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Button {
    id: picker
    objectName: "trendRunPicker"
    required property var history
    // The recording's counts while it is written, from the host.
    property string recordingDetail: ""
    signal showInFolderRequested(string localPath)
    readonly property var current: history.run
    readonly property string tooltip: current && current.tooltip
                                      ? current.tooltip + (history.writing && recordingDetail.length > 0 ? "\n" + recordingDetail : "")
                                      : ""
    Layout.fillWidth: true
    Layout.minimumWidth: Math.min(120, implicitWidth)
    Layout.maximumWidth: 260
    flat: true
    focusPolicy: Qt.TabFocus
    text: current && current.label ? current.label : qsTr("No run")
    contentItem: RowLayout {
        spacing: Type.tight
        Text {
            Layout.fillWidth: true
            text: picker.text
            font: picker.font
            color: Theme.textPrimary
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            Accessible.ignored: true
        }
        Text {
            text: "▾" // untranslated: a pictogram
            font: picker.font
            color: Theme.textSecondary
            Accessible.ignored: true
        }
    }
    Accessible.name: qsTr("Run")
    Accessible.description: tooltip
    ToolTip.visible: hovered && !runs.visible && tooltip.length > 0
    ToolTip.delay: 700
    ToolTip.text: tooltip
    onClicked: {
        if (runs.opened) {
            runs.close()
            return
        }
        picker.history.refresh()
        runs.open()
    }

    HistoryRows {
        id: runRows
        entries: picker.history.runs
        words: ["title", "detail", "tooltip", "unclean"]
        view: list
        active: runs.visible
    }
    // The run's index in history.runs now; -1 when it is there no more.
    function indexOf(key) { return history.runs.findIndex(function(run) { return run.key === key }) }

    Popup {
        id: runs
        objectName: "trendRunPopup"
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        y: picker.height
        width: Math.max(picker.width, Math.min(380, (Overlay.overlay ? Overlay.overlay.width : 380) - 2 * Type.padding))
        margins: Type.padding
        padding: Type.tight
        focus: true
        background: Rectangle {
            color: Theme.surface
            radius: Type.radius
            border.color: Theme.outline
        }
        onOpened: {
            if (picker.history.allRuns && allRuns.visible) {
                list.currentIndex = -1
                allRuns.forceActiveFocus(Qt.PopupFocusReason)
            } else {
                list.currentIndex = runRows.rowOf(picker.current.key)
                runRows.show()
                list.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
        contentItem: ColumnLayout {
            spacing: Type.tight
            // Every run on one axis: offered once the recording has two.
            ItemDelegate {
                id: allRuns
                objectName: "trendAllRuns"
                readonly property var entry: picker.history.allRunsEntry
                visible: entry.runs !== undefined && entry.runs > 1
                Layout.fillWidth: true
                highlighted: activeFocus
                padding: Type.tight
                leftPadding: Type.padding
                contentItem: ColumnLayout {
                    spacing: 0
                    Text {
                        Layout.fillWidth: true
                        text: allRuns.entry.title !== undefined ? allRuns.entry.title : ""
                        elide: Text.ElideRight
                        font.bold: picker.history.allRuns
                        color: Theme.textPrimary
                        Accessible.ignored: true
                    }
                    Text {
                        Layout.fillWidth: true
                        text: allRuns.entry.detail !== undefined ? allRuns.entry.detail : ""
                        elide: Text.ElideRight
                        font.pointSize: Type.caption
                        color: Theme.textMuted
                        Accessible.ignored: true
                    }
                }
                Accessible.name: (entry.title !== undefined ? entry.title : "") + ", " + (entry.detail !== undefined ? entry.detail : "")
                Accessible.description: entry.tooltip !== undefined ? entry.tooltip : ""
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: entry.tooltip !== undefined ? entry.tooltip : ""
                KeyNavigation.down: list
                Keys.onReturnPressed: choose()
                Keys.onEnterPressed: choose()
                onClicked: choose()
                function choose() {
                    picker.history.selectAllRuns()
                    runs.close()
                }
            }
            Rectangle { visible: allRuns.visible; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outlineVariant }
            ListView {
                id: list
                objectName: "trendRuns"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, Type.rowHeight * 2 * 8)
                clip: true
                model: runRows.model
                keyNavigationEnabled: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Runs of this recording")
                Keys.onReturnPressed: list.choose(list.currentIndex)
                Keys.onEnterPressed: list.choose(list.currentIndex)
                // Up from the newest run: All runs above it.
                Keys.onUpPressed: event => {
                    if (list.currentIndex <= 0 && allRuns.visible) {
                        list.currentIndex = -1
                        allRuns.forceActiveFocus(Qt.TabFocusReason)
                    } else {
                        list.decrementCurrentIndex()
                    }
                }
                function choose(index) {
                    if (index >= 0)
                        picker.history.selectRun(picker.indexOf(runRows.keyAt(index)))
                    runs.close()
                }
                delegate: ItemDelegate {
                    id: row
                    required property string key
                    required property string title
                    required property string detail
                    required property string tooltip
                    required property bool unclean
                    required property int index
                    objectName: "trendRun_" + index
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    padding: Type.tight
                    leftPadding: Type.padding
                    contentItem: ColumnLayout {
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: row.title
                            elide: Text.ElideRight
                            font.bold: row.key === picker.current.key && !picker.history.allRuns
                            color: row.unclean ? Theme.warning : Theme.textPrimary
                            Accessible.ignored: true
                        }
                        Text {
                            Layout.fillWidth: true
                            text: row.detail
                            elide: Text.ElideRight
                            font.pointSize: Type.caption
                            color: Theme.textMuted
                            Accessible.ignored: true
                        }
                    }
                    Accessible.name: row.title + ", " + row.detail
                    Accessible.description: row.tooltip
                    ToolTip.visible: hovered
                    ToolTip.delay: 700
                    ToolTip.text: row.tooltip
                    onClicked: list.choose(row.index)
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outlineVariant }
            Label {
                objectName: "trendRunPath"
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: picker.history.databasePath
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.pointSize: Type.caption
                color: Theme.textSecondary
                Accessible.name: qsTr("Recording file %1").arg(picker.history.databasePath)
            }
            RowLayout {
                spacing: Type.spacing
                Button {
                    objectName: "trendCopyPath"
                    flat: true
                    text: qsTr("Copy path")
                    onClicked: {
                        Clipboard.setText(picker.history.databasePath)
                        runs.close()
                    }
                }
                Button {
                    objectName: "trendShowInFolder"
                    flat: true
                    text: qsTr("Show in folder")
                    onClicked: {
                        picker.showInFolderRequested(picker.history.databasePath)
                        runs.close()
                    }
                }
            }
        }
    }
}
