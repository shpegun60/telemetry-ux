// Which array a TelemetryArrayPanel shows: a field with the array's path that
// opens the list of the device's arrays, narrowed by what is typed. Every word
// typed has to be somewhere in the path, in any order and any letters. The
// arrows, Page Up and Page Down go through it, Enter takes one, Esc leaves it. A
// whole path that the list has no room for is taken as typed. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Telemetry.UX

Basic.AbstractButton {
    id: chooser
    property string path: ""
    property var paths: []
    // What the list says where it has nothing to show.
    property string emptyText: ""
    // Whether a typed path that is not in the list is an array of the device.
    property var accepts: null
    signal chosen(string path)

    function open() {
        popup.open()
    }
    function take(path) {
        popup.close()
        chosen(path)
    }

    implicitWidth: Math.round(Type.bodyPixels * 18)
    implicitHeight: Type.controlHeight
    leftPadding: Type.padding
    rightPadding: Type.padding + mark.width + Type.spacing
    focusPolicy: Qt.StrongFocus
    onClicked: open()
    Keys.onDownPressed: open()
    Accessible.role: Accessible.ComboBox
    Accessible.name: path.length > 0 ? qsTr("Array: %1").arg(path) : qsTr("Choose an array")
    contentItem: Item {
        PathLabel {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            visible: chooser.path.length > 0
            path: chooser.path
        }
        Label {
            anchors.fill: parent
            visible: chooser.path.length === 0
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Choose an array…")
            color: Theme.textMuted
            elide: Text.ElideRight
        }
    }
    background: Rectangle {
        radius: Type.radius
        color: chooser.down || popup.visible ? Theme.statePressed : chooser.hovered ? Theme.stateHover : Theme.surfaceWindow
        border.width: chooser.visualFocus ? 2 : 1
        border.color: chooser.visualFocus ? Theme.focusRing : Theme.outline
    }
    Text {
        id: mark
        x: chooser.width - width - Type.padding
        y: Math.round((chooser.height - height) / 2)
        text: "▾"
        font.pixelSize: Math.round(Type.bodyPixels * 0.9)
        color: Theme.textSecondary
        Accessible.ignored: true
    }

    Popup {
        id: popup
        objectName: "arrayChooserPopup"
        readonly property var matches: {
            const words = find.text.toLowerCase().split(/\s+/).filter(word => word.length > 0)
            return words.length === 0 ? chooser.paths
                : chooser.paths.filter(path => {
                    const at = path.toLowerCase()
                    return words.every(word => at.includes(word))
                })
        }
        readonly property string words: chooser.paths.length === 0 ? chooser.emptyText
            : matches.length === 0 ? qsTr("No array has “%1” in its path.").arg(find.text.trim())
            : find.text.trim().length > 0 ? qsTr("%L1 of %L2 arrays").arg(matches.length).arg(chooser.paths.length)
            : chooser.paths.length > most ? qsTr("%L1 arrays").arg(chooser.paths.length) : ""
        // The rows shown at once; past them the words say how many there are.
        readonly property int most: 12
        function takeCurrent() {
            const typed = find.text.trim()
            if (chooser.accepts && chooser.paths.indexOf(typed) < 0 && chooser.accepts(typed))
                chooser.take(typed)
            else if (list.currentIndex >= 0 && list.currentIndex < matches.length)
                chooser.take(matches[list.currentIndex])
        }
        y: chooser.height + 1
        width: Math.max(chooser.width, Math.min(Type.bodyPixels * 28, chooser.Window.width - 2 * Type.padding))
        padding: 1
        margins: Type.tight
        focus: true
        onAboutToShow: {
            find.text = ""
            list.currentIndex = Math.max(0, chooser.paths.indexOf(chooser.path))
            list.positionViewAtIndex(list.currentIndex, ListView.Center)
        }
        onOpened: find.forceActiveFocus(Qt.PopupFocusReason)
        onClosed: chooser.forceActiveFocus(Qt.PopupFocusReason)
        background: Rectangle {
            color: Theme.surface
            border.width: 1
            border.color: Theme.outline
            radius: Type.radius
        }
        contentItem: ColumnLayout {
            spacing: 0
            TextField {
                id: find
                objectName: "arrayFind"
                Layout.fillWidth: true
                Layout.margins: Type.spacing
                placeholderText: qsTr("Part of its path")
                Accessible.name: qsTr("Find an array by a part of its path")
                Accessible.description: popup.words
                onAccepted: popup.takeCurrent()
                Keys.onUpPressed: list.decrementCurrentIndex()
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onPressed: event => {
                    const page = Math.max(1, Math.floor(list.height / Type.rowHeight) - 1)
                    if (event.key === Qt.Key_PageDown)
                        list.currentIndex = Math.min(list.count - 1, list.currentIndex + page)
                    else if (event.key === Qt.Key_PageUp)
                        list.currentIndex = Math.max(0, list.currentIndex - page)
                    else
                        return
                    event.accepted = true
                }
            }
            ListView {
                id: list
                objectName: "arrayList"
                visible: count > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(count, popup.most) * Type.rowHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: popup.matches
                currentIndex: 0
                // The array whose whole path is typed, or else the first.
                onModelChanged: {
                    const typed = find.text.trim(), low = typed.toLowerCase()
                    const whole = popup.matches.indexOf(typed)
                    currentIndex = Math.max(0, whole >= 0 ? whole : popup.matches.findIndex(path => path.toLowerCase() === low))
                }
                highlightMoveDuration: 0
                keyNavigationEnabled: false
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Arrays of this device")
                delegate: Basic.ItemDelegate {
                    id: row
                    required property string modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    objectName: "arrayRow"
                    width: ListView.view.width
                    height: Type.rowHeight
                    leftPadding: Type.groupSpacing
                    rightPadding: Type.groupSpacing
                    topPadding: 0
                    bottomPadding: 0
                    focusPolicy: Qt.NoFocus
                    Accessible.name: modelData
                    onClicked: chooser.take(modelData)
                    contentItem: Item {
                        PathLabel {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            path: row.modelData
                            leafWeight: row.modelData === chooser.path ? Font.DemiBold : Font.Normal
                            prefixColor: row.current ? Theme.selectedForeground : Theme.textMuted
                            leafColor: row.current ? Theme.selectedForeground : Theme.textPrimary
                        }
                    }
                    background: Rectangle {
                        color: row.current ? Theme.stateSelected : row.hovered ? Theme.stateHover : "transparent"
                    }
                }
            }
            Label {
                objectName: "arrayFindWords"
                visible: text.length > 0
                Layout.fillWidth: true
                Layout.margins: Type.spacing
                Layout.leftMargin: Type.groupSpacing
                text: popup.words
                wrapMode: Text.Wrap
                font.pointSize: Type.caption
                color: Theme.textSecondary
            }
        }
    }
}
