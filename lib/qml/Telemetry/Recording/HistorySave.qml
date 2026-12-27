// Every reading out of a recording: a picture of a disk that opens the list of what goes into the file, each with its
// times and how many rows it will be, before anybody is asked where. MIT.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

IconToolButton {
    id: button
    objectName: "historySave"
    // {what, text, detail, note, none, pending}: the panel says them; pending: its rows are not
    // counted yet, and the list waits for them, but not for long.
    property var savings: []
    property bool offered: true
    // The file that is being saved now.
    property string busyWith: ""
    // As they were when the list opened: a recording that goes on moves nothing under the keys. What
    // was still being counted then comes in its row.
    property var shown: []
    signal aboutToShow()
    signal chosen(string what)
    iconName: "save"
    text: qsTr("Save readings as CSV…")
    ToolTip.visible: (hovered || visualFocus) && !list.visible
    enabled: offered && busyWith.length === 0
    disabledReason: busyWith.length > 0 ? qsTr("%1 is being saved").arg(busyWith) : qsTr("nothing recorded yet")
    Accessible.role: Accessible.ButtonMenu
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    onClicked: {
        if (list.opened || late.running) {
            closeList()
            return
        }
        late.restart()
        aboutToShow()
    }
    // They are told of twice at the least: asked for, then counted.
    onSavingsChanged: {
        if (late.running && savings.length > 0 && savings.every(entry => !entry.pending))
            open()
        else if (list.visible && savings.length === shown.length)
            shown = savings
    }
    function closeList() {
        late.stop()
        list.close()
    }
    function open() {
        late.stop()
        shown = savings
        if (shown.length > 0)
            list.open()
    }
    Timer { id: late; interval: 200; onTriggered: button.open() }

    HistoryPopup {
        id: list
        objectName: "historySaveList"
        width: Math.min(29 * Type.bodyPixels, (Overlay.overlay ? Overlay.overlay.width : 380) - 2 * Type.padding)
        x: button.width - width
        y: button.height + Type.tight
        onOpened: {
            rows.currentIndex = 0
            rows.forceActiveFocus(Qt.PopupFocusReason)
        }
        contentItem: ColumnLayout {
            spacing: Type.tight
            Label {
                Layout.fillWidth: true
                leftPadding: Type.padding
                topPadding: Type.tight
                text: qsTr("Save every reading as CSV")
                wrapMode: Text.Wrap
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
            ListView {
                id: rows
                objectName: "historySavings"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.ceil(contentHeight)
                interactive: false
                cacheBuffer: 1000
                model: button.shown.length
                keyNavigationEnabled: true
                Accessible.role: Accessible.List
                Accessible.name: qsTr("What to save")
                function choose(index) {
                    const entry = button.shown[index]
                    if (!entry || entry.none)
                        return
                    list.close()
                    button.chosen(entry.what)
                }
                Keys.onReturnPressed: choose(currentIndex)
                Keys.onEnterPressed: choose(currentIndex)
                Keys.onSpacePressed: choose(currentIndex)
                delegate: ItemDelegate {
                    id: row
                    required property int index
                    readonly property var entry: button.shown[index] || ({ what: "", text: "", detail: "", note: "", none: true })
                    objectName: "historySave_" + entry.what
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    enabled: !entry.none
                    padding: Type.tight
                    leftPadding: Type.padding
                    background: Rectangle {
                        radius: Type.radius
                        color: row.down ? Theme.statePressed : row.highlighted ? Theme.stateSelected : row.hovered ? Theme.stateHover : "transparent"
                    }
                    contentItem: ColumnLayout {
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: row.entry.text
                            elide: Text.ElideRight
                            font: row.font
                            color: row.enabled ? Theme.textPrimary : Theme.textDisabled
                            Accessible.ignored: true
                        }
                        Text {
                            objectName: "historySaveDetail"
                            Layout.fillWidth: true
                            text: row.entry.detail
                            wrapMode: Text.Wrap
                            font.pointSize: Type.caption
                            color: row.highlighted ? Theme.textPrimary : Theme.textMuted
                            Accessible.ignored: true
                        }
                        Text {
                            objectName: "historySaveNote"
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: row.entry.note
                            wrapMode: Text.Wrap
                            font.pointSize: Type.caption
                            color: row.highlighted ? Theme.textPrimary : Theme.warning
                            Accessible.ignored: true
                        }
                    }
                    Accessible.name: [entry.text, entry.detail, entry.note].filter(part => part.length > 0).join(", ")
                    onClicked: rows.choose(row.index)
                }
            }
        }
    }
}
