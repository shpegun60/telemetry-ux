// What a panel's own last action did, in one line under its tools, with one link: "15 events cleared. Undo". It
// goes by its cross, with its link, or with the next thing said; all but what lasts also with pass(). MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Telemetry.UX

Rectangle {
    id: line
    property string said: ""
    property string link: ""
    property var action: null
    property bool failed: false
    property bool lasting: false

    function say(words, link, action, options) {
        line.said = words
        line.link = link || ""
        line.action = action || null
        line.failed = !!options && options.failed === true
        line.lasting = !!options && options.lasting === true
        Accessible.announce(words)
    }
    function close() {
        said = ""
        action = null
        lasting = false
    }
    function pass() {
        if (!lasting)
            close()
    }

    color: failed ? Theme.errorContainer : Theme.surface
    implicitHeight: Math.max(Type.rowHeight, words.implicitHeight) + 2 * Type.tight

    RowLayout {
        anchors { fill: parent; leftMargin: Type.padding; rightMargin: Type.tight }
        spacing: Type.spacing
        Label {
            id: words
            objectName: "noticeText"
            Layout.fillWidth: !act.visible
            Layout.maximumWidth: line.width - (act.visible ? act.implicitWidth : 0) - cross.width - 4 * Type.padding
            text: line.said
            textFormat: Text.PlainText
            font.pointSize: Type.caption
            wrapMode: Text.Wrap
            color: line.failed ? Theme.error : Theme.textSecondary
        }
        LinkButton {
            id: act
            objectName: "noticeLink"
            visible: line.link.length > 0
            font.pointSize: Type.caption
            tint: Theme.textPrimary
            text: line.link
            onClicked: {
                const what = line.action
                line.close()
                if (what)
                    what()
            }
        }
        Item { Layout.fillWidth: true; visible: act.visible }
        Basic.ToolButton {
            id: cross
            objectName: "noticeClose"
            implicitWidth: Type.rowHeight
            implicitHeight: Type.rowHeight
            focusPolicy: Qt.TabFocus
            text: qsTr("Close")
            contentItem: Label {
                text: "×"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: Theme.textSecondary
            }
            background: Rectangle {
                radius: Type.radius
                color: cross.hovered ? Theme.stateHover : "transparent"
                border.width: cross.visualFocus ? 2 : 0
                border.color: Theme.focusRing
            }
            onClicked: line.close()
            Accessible.name: text
        }
    }
}
