// A whole array as a picture: the samples of a signal as a line, the lines of a
// spectrum as bars. The pointer, the arrows, Home and End read a number off it.
//
//   TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }
//   TelemetryArrayPlot { array: spectrum; step: 50; stepUnit: "Hz"; form: TelemetryArrayPlot.Bars }
//
// MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

FocusScope {
    id: root
    enum Form { Line, Bars }
    // A TelemetryArray: what is read, and how often.
    property alias array: view.array
    // Where each number stands: first + index * step, in stepUnit ("s", "Hz").
    property alias first: view.first
    property alias step: view.step
    property alias stepUnit: view.stepUnit
    property int form: TelemetryArrayPlot.Line
    // The value axis, where it is not fitted to the numbers.
    property alias from: view.from
    property alias to: view.to
    property color curveColor: "#58a6ff"
    // The number the cursor stands at, -1 for none, and what it says there.
    property alias cursor: view.cursor
    readonly property alias cursorText: view.cursorText
    readonly property string problem: array ? array.problem : ""
    readonly property int status: array ? array.status : Telemetry.Idle

    implicitWidth: 480
    implicitHeight: 220
    activeFocusOnTab: true
    Accessible.role: Accessible.Chart
    Accessible.name: array ? qsTr("%1, %L2 numbers").arg(array.path).arg(array.count) : qsTr("No array")
    Accessible.description: cursorText

    Keys.onPressed: event => {
        if (!array || array.count === 0)
            return
        const at = view.cursor
        const far = event.modifiers & Qt.ControlModifier ? Math.max(1, Math.round(array.count / 20)) : 1
        if (event.key === Qt.Key_Left)
            view.cursor = Math.max(0, at - far)
        else if (event.key === Qt.Key_Right)
            view.cursor = at < 0 ? 0 : at + far
        else if (event.key === Qt.Key_Home)
            view.cursor = 0
        else if (event.key === Qt.Key_End)
            view.cursor = array.count - 1
        else if (event.key === Qt.Key_Escape && at >= 0)
            view.cursor = -1
        else
            return
        event.accepted = true
    }

    TelemetryArrayView {
        id: view
        objectName: "arrayView"
        anchors.fill: parent
        anchors.margins: 3
        form: root.form === TelemetryArrayPlot.Bars ? TelemetryArrayView.Bars : TelemetryArrayView.Line
        curveColor: root.curveColor
        gridColor: Theme.outlineVariant
        labelColor: Theme.textSecondary
        cursorColor: Theme.textPrimary
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
        // The last reading of a device that is gone stays, as one that is past.
        opacity: !root.array || root.array.available ? 1 : 0.5
        HoverHandler {
            id: pointer
            onPointChanged: if (hovered)
                view.cursor = view.indexAt(point.position.x)
            onHoveredChanged: if (!hovered && !root.activeFocus)
                view.cursor = -1
        }
        TapHandler { onTapped: root.forceActiveFocus(Qt.MouseFocusReason) }
    }
    Label {
        objectName: "arrayCursorText"
        visible: text.length > 0
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 3
        text: view.cursorText
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
        color: Theme.textPrimary
    }
    Label {
        objectName: "arrayProblem"
        visible: text.length > 0
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 2 * Type.padding)
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        padding: Type.padding
        text: root.problem.length > 0 ? root.problem
            : !root.array ? qsTr("This plot names no array.")
            : root.array.count === 0 ? qsTr("Waiting for the first reading…") : ""
        color: Theme.textSecondary
        background: Rectangle {
            color: Theme.surface
            radius: Type.radius
            border.color: Theme.outlineVariant
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: root.activeFocus
        color: "transparent"
        radius: Type.radius
        border.width: 2
        border.color: Theme.focusRing
    }
}
