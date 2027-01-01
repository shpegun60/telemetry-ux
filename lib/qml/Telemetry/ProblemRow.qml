// One problem in the list of TelemetryProblemsPanel: how bad, its words, where it leads, what mends it, where from and
// since when. The current row says all of its words and its list, and what a narrow panel left out. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
import "FilesPanels.js" as Panels

ItemDelegate {
    id: row
    objectName: "problemRow"
    required property int index
    // The roles through the model: an ItemDelegate has a text of its own.
    required property var model
    property bool narrow: false
    // One of the rows has a list: the arrow's room is there on every row, and the columns stay in line.
    property bool lists: false
    property string fix: ""
    // A second way, on the open row alone.
    property string also: ""
    property bool place: false
    // What the scroll bar takes.
    property real edge: 0
    property real sourceWidth: 0
    property real sinceWidth: 0
    signal mended()
    signal otherwise()
    signal went()
    signal menuAsked(real x, real y)

    readonly property bool isCurrent: ListView.isCurrentItem
    readonly property bool focusedList: ListView.view.activeFocus
    // A row that leaves has no roles any more.
    readonly property string words: model.text ?? ""
    readonly property string detail: model.detail ?? ""
    readonly property bool grouped: detail.length > 0
    // With little room both stand under the words.
    readonly property bool under: isCurrent && narrow && also.length > 0
    readonly property color ink: highlighted && focusedList ? Theme.selectedForeground : Theme.textPrimary
    readonly property color quiet: highlighted ? ink : Theme.textMuted
    readonly property string severityWord: model.severity >= 2 ? qsTr("Error") : qsTr("Warning")
    readonly property string from: qsTr("%1, since %2").arg(model.source).arg(model.sinceText)

    width: ListView.view.width
    // Measured after the layout has answered, not in the middle of it: a panel that comes into another window, or
    // from behind another tab, gives its rows a width and a height at once, and the one changes the other.
    property real wordsHeight: 0
    function measure() { wordsHeight = content.implicitHeight }
    implicitHeight: isCurrent ? Math.max(Type.rowHeight, wordsHeight) : Type.rowHeight
    highlighted: isCurrent
    leftPadding: Type.padding
    rightPadding: Type.padding + edge
    topPadding: 0
    bottomPadding: 0
    background: Rectangle {
        color: row.highlighted ? (row.focusedList ? Theme.stateSelected : Theme.stateSelectedInactive)
             : row.hovered ? Theme.stateHover : "transparent"
        border.width: row.index === 0 && row.focusedList && row.ListView.view.currentIndex < 0 ? 2 : 0
        border.color: Theme.focusRing
    }
    Accessible.name: Panels.fill(qsTr("%1, %2, %3, since %4"), severityWord, model.source,
                                 isCurrent && grouped ? words + ", " + detail.split("\n").join(", ") : words, model.sinceText)
    ToolTip.visible: hovered && narrow && !isCurrent
    ToolTip.delay: 600
    ToolTip.text: from

    FontMetrics { id: metrics; font.pointSize: Type.body }
    component Way: LinkButton {
        // By Tab only from its own row: the arrows choose the row.
        focusPolicy: row.isCurrent || activeFocus ? Qt.StrongFocus : Qt.NoFocus
        font.pointSize: Type.caption
        tint: row.ink
        Accessible.name: qsTr("%1: %2").arg(text).arg(row.words)
    }

    contentItem: RowLayout {
        id: content
        spacing: Type.padding
        onImplicitHeightChanged: Qt.callLater(row.measure)
        ToolIcon {
            Layout.preferredWidth: Type.iconSize
            Layout.preferredHeight: Type.rowHeight
            Layout.alignment: Qt.AlignTop
            name: row.model.severity >= 2 ? "error" : "warning"
            color: row.model.severity >= 2 ? Theme.error : Theme.warning
            Accessible.ignored: true
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 0
            Label {
                objectName: "problemText"
                Layout.fillWidth: true
                Layout.minimumHeight: Type.rowHeight
                // Its first line stays where it was when it opens.
                topPadding: row.isCurrent ? Math.max(0, Math.round((Type.rowHeight - metrics.height) / 2)) : 0
                bottomPadding: topPadding
                verticalAlignment: row.isCurrent ? Text.AlignTop : Text.AlignVCenter
                textFormat: Text.PlainText
                text: row.isCurrent && row.grouped ? row.words + "\n" + row.detail : row.words
                color: row.ink
                elide: row.isCurrent ? Text.ElideNone : Text.ElideRight
                wrapMode: row.isCurrent ? Text.Wrap : Text.NoWrap
                // The words, a list of twenty and "and 12 more".
                maximumLineCount: row.isCurrent ? 30 : 1
            }
            Label {
                objectName: "problemFrom"
                visible: row.isCurrent && row.narrow
                Layout.fillWidth: true
                bottomPadding: 2
                font.pointSize: Type.caption
                color: row.quiet
                elide: Text.ElideRight
                text: row.from
            }
            Flow {
                visible: row.under
                Layout.fillWidth: true
                Layout.leftMargin: -Type.tight
                spacing: Type.padding
                Way { objectName: "problemFixUnder"; text: row.fix; onClicked: row.mended() }
                Way { objectName: "problemAlsoUnder"; text: row.also; onClicked: row.otherwise() }
            }
        }
        LinkButton {
            objectName: "problemGoTo"
            // On every row that leads somewhere; with little room on the open one.
            visible: row.place && (row.isCurrent || !row.narrow)
            Layout.alignment: Qt.AlignTop
            // By Tab only from its own row: the arrows choose the row.
            focusPolicy: row.isCurrent || activeFocus ? Qt.StrongFocus : Qt.NoFocus
            font.pointSize: Type.caption
            tint: row.highlighted ? row.ink : Theme.textSecondary
            text: qsTr("Go to")
            Accessible.name: qsTr("Go to: %1").arg(row.words)
            onClicked: row.went()
        }
        Way {
            objectName: "problemFix"
            visible: row.fix.length > 0 && !row.under
            Layout.alignment: Qt.AlignTop
            text: row.fix
            onClicked: row.mended()
        }
        Way {
            objectName: "problemAlso"
            visible: row.isCurrent && row.also.length > 0 && !row.under
            Layout.alignment: Qt.AlignTop
            text: row.also
            onClicked: row.otherwise()
        }
        Label {
            objectName: "problemSource"
            visible: !row.narrow
            Layout.preferredWidth: row.sourceWidth
            Layout.preferredHeight: Type.rowHeight
            Layout.alignment: Qt.AlignTop
            verticalAlignment: Text.AlignVCenter
            font.pointSize: Type.caption
            color: row.quiet
            elide: Text.ElideRight
            text: row.model.source ?? ""
        }
        Label {
            objectName: "problemSince"
            visible: !row.narrow
            Layout.preferredWidth: row.sinceWidth
            Layout.preferredHeight: Type.rowHeight
            Layout.alignment: Qt.AlignTop
            verticalAlignment: Text.AlignVCenter
            font.family: Type.fixedFamily
            font.pointSize: Type.caption
            color: row.quiet
            text: row.model.sinceText ?? ""
        }
        Item {
            visible: row.lists
            Layout.preferredWidth: Type.iconSize
            Layout.preferredHeight: Type.rowHeight
            Layout.alignment: Qt.AlignTop
            Chevron {
                objectName: "problemChevron"
                anchors.centerIn: parent
                visible: row.grouped
                open: row.isCurrent
                color: row.highlighted ? row.ink : Theme.textSecondary
            }
        }
    }

    onClicked: {
        ListView.view.currentIndex = index
        ListView.view.forceActiveFocus()
    }
    onDoubleClicked: if (place) went()
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: point => {
            row.ListView.view.currentIndex = row.index
            row.menuAsked(point.position.x, point.position.y)
        }
    }
}
