// The earlier files that are kept of one: when the device had them, and which of them a person wrote there. One that is chosen opens in a tab. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Dialog {
    id: dialog
    objectName: "filesEarlier"
    property TelemetryFiles files: null
    signal chosen(string file)
    signal folderAsked(string file)
    // Of this file, a copy or one of them, and what it is called.
    function look(file, name) {
        own.name = name
        own.all = files.versionsOf(file)
        list.currentIndex = 0
        if (own.all.length > 0)
            open()
    }

    QtObject {
        id: own
        property string name: ""
        property var all: []
        function choose(row) {
            const one = all[row]
            if (!one)
                return
            dialog.close()
            dialog.chosen(one.file)
        }
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.max(264, Math.min(30 * Type.bodyPixels, (parent ? parent.width : 440) - 2 * Type.groupSpacing))
    modal: true
    focus: true
    title: qsTr("Earlier versions of %1").arg(own.name)
    onOpened: list.forceActiveFocus(Qt.TabFocusReason)

    contentItem: ColumnLayout {
        spacing: Type.padding
        Label {
            objectName: "filesEarlierWords"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textSecondary
            text: qsTr("One opens in a tab of its own, and your copy stays as it is.")
        }
        ListView {
            id: list
            objectName: "filesEarlierList"
            Layout.fillWidth: true
            // As many as there is room for, eight at most.
            Layout.preferredHeight: Math.min(8, count) * Type.rowHeight
            Layout.minimumHeight: Type.rowHeight
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            activeFocusOnTab: true
            model: own.all
            Accessible.role: Accessible.List
            Accessible.name: dialog.title
            ScrollBar.vertical: ScrollBar {}
            Keys.onReturnPressed: own.choose(currentIndex)
            Keys.onEnterPressed: own.choose(currentIndex)
            Keys.onSpacePressed: own.choose(currentIndex)
            delegate: ItemDelegate {
                id: row
                required property var modelData
                required property int index
                readonly property bool current: ListView.isCurrentItem
                objectName: "filesEarlierRow"
                width: ListView.view.width
                height: Type.rowHeight
                leftPadding: Type.spacing
                rightPadding: Type.spacing
                topPadding: 0
                bottomPadding: 0
                focusPolicy: Qt.NoFocus
                text: qsTr("%1, %2").arg(Panels.exactTime(modelData.at)).arg(modelData.wasCopy ? qsTr("as your copy was") : modelData.yours ? qsTr("as you wrote it") : qsTr("as the device had it"))
                onClicked: own.choose(index)
                contentItem: Label {
                    text: row.text
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    color: row.current ? Theme.selectedForeground : Theme.textPrimary
                }
                background: Rectangle {
                    color: row.current ? (list.activeFocus ? Theme.stateSelected : Theme.stateSelectedInactive) : row.hovered ? Theme.stateHover : "transparent"
                }
            }
        }
        LinkButton {
            objectName: "filesEarlierFolder"
            text: qsTr("Show it in its folder")
            onClicked: {
                const one = own.all[list.currentIndex]
                dialog.close()
                if (one)
                    dialog.folderAsked(one.file)
            }
        }
    }
    footer: Item {
        implicitHeight: cancel.implicitHeight + 2 * Type.groupSpacing
        Button {
            id: cancel
            objectName: "filesEarlierCancel"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Type.groupSpacing }
            text: qsTr("Cancel")
            onClicked: dialog.reject()
        }
    }
}
