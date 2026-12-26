// How many problems there are now, for a window where their list has no place or is on another page.
//
//   TelemetryConnectionBar { session: dev; TelemetryProblemsButton { log: dev.log } }
//
// - A press opens the list right there; Esc closes it. Where the program has a TelemetryProblemsPanel of its own,
//   `opensList: false` and `onClicked: pages.currentIndex = 1` lead to that.
// - `quiet: true` is for a status bar: both counts always, without a fill.
//
// May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.AbstractButton {
    id: button
    objectName: "problemsButton"
    // A TelemetrySession's `log`, or a TelemetryLog of the program's own.
    property TelemetryLog log: null
    property bool opensList: true
    property bool quiet: false
    // As the panel's.
    property var fixFor: null
    signal fix(string key)
    signal goTo(string key)

    QtObject {
        id: own
        readonly property int errors: button.log ? button.log.problems.errorCount : 0
        readonly property int warnings: button.log ? button.log.problems.warningCount : 0
        readonly property bool none: errors + warnings === 0
        readonly property string words: {
            const parts = [errors === 1 ? qsTr("1 error") : errors > 1 ? qsTr("%L1 errors").arg(errors) : "",
                           warnings === 1 ? qsTr("1 warning") : warnings > 1 ? qsTr("%L1 warnings").arg(warnings) : ""]
            return parts.filter(part => part.length > 0).join(", ") || qsTr("No problems")
        }
        // A tip that is open speaks of the count before.
        onWordsChanged: button.ToolTip.hide()
        // Somebody hears goTo().
        property bool leads: false
    }
    Component.onCompleted: {
        own.leads = Listeners.any(button, "goTo")
        if (!log)
            Listeners.warn(button, "this button has no log. Write log: Device.log")
        if (fixFor !== null && !Listeners.any(button, "fix"))
            Listeners.warn(button, "fixFor has no onFix, so its link does nothing. Write onFix: key => ...")
    }

    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    leftPadding: quiet ? 2 : Type.groupSpacing
    rightPadding: leftPadding
    topPadding: 0
    bottomPadding: 0
    implicitHeight: quiet ? Type.rowHeight : Type.controlHeight
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    ToolTip.visible: (hovered || visualFocus) && !popup.visible
    ToolTip.delay: 700
    ToolTip.text: qsTr("%1. Show Problems").arg(own.words)
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("%1. Show Problems").arg(own.words)
    onClicked: if (opensList) popup.visible ? popup.close() : popup.show()

    component Count: Row {
        id: one
        property string glyph
        property color ink
        property int number
        spacing: Type.tight
        visible: button.quiet || number > 0
        ToolIcon {
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            name: one.glyph
            color: one.number > 0 ? one.ink : Theme.textMuted
        }
        Label {
            objectName: "problemsButtonNumber"
            anchors.verticalCenter: parent.verticalCenter
            font.pointSize: button.quiet ? Type.caption : Type.body
            color: one.number === 0 ? Theme.textMuted : button.quiet ? Theme.textSecondary : Theme.textPrimary
            text: qsTr("%L1").arg(one.number)
        }
    }
    contentItem: Row {
        spacing: 6
        Label {
            objectName: "problemsButtonNone"
            visible: own.none && !button.quiet
            anchors.verticalCenter: parent.verticalCenter
            text: own.words
            font.pointSize: Type.body
            color: Theme.textMuted
        }
        Count {
            objectName: "problemsButtonErrors"
            anchors.verticalCenter: parent.verticalCenter
            glyph: "error"
            ink: Theme.error
            number: own.errors
        }
        Count {
            objectName: "problemsButtonWarnings"
            anchors.verticalCenter: parent.verticalCenter
            glyph: "warning"
            ink: Theme.warning
            number: own.warnings
        }
    }
    background: Rectangle {
        readonly property bool plain: button.quiet || own.none
        radius: Type.radius
        color: plain ? (button.down ? Theme.statePressed : button.hovered ? Theme.stateHover : "transparent")
             : own.errors > 0 ? Theme.errorContainer : Theme.warningContainer
        border.width: button.visualFocus ? 2 : !plain && button.hovered ? 1 : 0
        border.color: button.visualFocus ? Theme.focusRing : own.errors > 0 ? Theme.error : Theme.warning
    }

    Popup {
        id: popup
        objectName: "problemsPopup"
        // Under the button, its right edge at the button's; above it where there is no room.
        readonly property var window: button.Window.window
        readonly property real room: window ? window.width - 2 * Type.groupSpacing : Type.bodyPixels * 38
        readonly property real under: window ? window.height - button.mapToItem(null, 0, button.height).y : 1000
        // The list is made when it is first asked for.
        readonly property TelemetryProblemsPanel list: place.item as TelemetryProblemsPanel
        function show() {
            place.active = true
            open()
        }
        width: Math.min(Type.bodyPixels * 38, room)
        height: (list ? list.implicitHeight : Type.rowHeight) + 2
        x: button.width - width
        y: under < height + 2 * Type.groupSpacing ? -height - Type.tight : button.height + Type.tight
        margins: Type.groupSpacing
        padding: 1
        focus: true
        background: Rectangle { color: Theme.surfaceWindow; border.color: Theme.outline; radius: Type.radius }
        onOpened: if (list) list.focusList()
        onClosed: button.forceActiveFocus(Qt.PopupFocusReason)
        contentItem: Loader {
            id: place
            active: false
            sourceComponent: TelemetryProblemsPanel {
                objectName: "problemsPopupPanel"
                title: ""
                log: button.log
                fixFor: button.fixFor
                onFix: key => button.fix(key)
            }
        }
        // Where the button's own goTo() is heard, the list has it too.
        Connections {
            target: own.leads ? popup.list : null
            function onGoTo(key) {
                popup.close()
                button.goTo(key)
            }
        }
        Connections {
            target: button.log ? button.log.problems : null
            function onPlaceAsked() { popup.close() }
        }
    }
}
