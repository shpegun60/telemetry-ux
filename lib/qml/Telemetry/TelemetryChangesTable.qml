// What changed in a device's description, as a table: the rows of descriptionRows()
// (DescriptionRows.hpp), which has their order, their weight and their advice. What breaks the
// program and what misleads it stands in the warning colour, the rest in the ordinary one, and a
// thin line parts the three. MIT.
//
//   TelemetryChangesTable { changes: dev.changes; Layout.fillWidth: true }
//
// TelemetryRefusal has it inside. A window of your own takes it for the changes of a session, or
// for those between any two descriptions, which its C++ gives it from descriptionRows().
//
// - Its height is its rows', up to about eight of them; more scroll, by the keys as well.
// - Where it is narrow, what to do goes under each change, and then both values too.
//
// May still change.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Rectangle {
    id: table
    // The rows as session.changes or descriptionRows() gives them.
    property var changes: []
    // Whether whoever sees this builds the program: then what to do stands with each.
    property bool advising: true
    property font font
    font.pointSize: Type.body

    implicitHeight: list.y + list.height + 1
    color: Theme.surfaceWindow
    border.width: list.activeFocus ? 2 : 1
    border.color: list.activeFocus ? Theme.focusRing : Theme.outlineVariant
    radius: Type.radius

    QtObject {
        id: own
        // Taken once: a list that comes from C++ is made anew each time it is looked at.
        readonly property var rows: {
            const all = table.changes
            return Array.from(all, (change, at) => ({ change: change, was: placed(change, "gone", change.was), is: placed(change, "added", change.is),
                                                      parted: at > 0 && all[at - 1].weight !== change.weight }))
        }
        // A member that is new or gone, with the one that it stands before.
        function placed(change, what, type) { return change.what === what && change.standsBefore ? qsTr("%1, before %2").arg(type).arg(change.standsBefore) : type }
        function called(what) {
            switch (what) {
            case "added": return qsTr("New")
            case "gone": return qsTr("Gone")
            case "type": return qsTr("Type")
            case "access": return qsTr("Access")
            case "ask": return qsTr("Question")
            case "unit": return qsTr("Unit")
            case "range": return qsTr("Range")
            case "step": return qsTr("Step")
            case "decimals": return qsTr("Decimals")
            case "default": return qsTr("Default")
            case "order": return qsTr("Order")
            }
            return qsTr("Other")
        }
        // Both values on one line of their own; two orders of a struct's members have a line each.
        function both({ change, was, is }) {
            return change.what === "order" || change.was.length === 0 && change.is.length === 0 ? ""
                : change.what === "gone" ? qsTr("was %1").arg(was) : change.what === "added" ? qsTr("is %1").arg(is)
                : qsTr("was %1, is %2 now").arg(was || qsTr("none")).arg(is || qsTr("none"))
        }

        // The columns, each as wide as its words want to be, over the rows a person sees first.
        readonly property int gap: Type.columnGap
        readonly property var widths: {
            // Measured anew once the metrics have the font, which is a moment after the table has it.
            void metrics.font
            void captions.font
            const first = rows.slice(0, 200), seen = first.map(row => row.change)
            const widest = (title, texts) => Math.ceil(Math.max(captions.advanceWidth(title), ...texts.map(text => metrics.advanceWidth(text)))) + 2
            return {
                path: widest(qsTr("Field"), seen.map(change => change.path)),
                what: widest(qsTr("Changed"), seen.map(change => called(change.what))),
                was: widest(qsTr("Was"), first.map(row => row.was)),
                is: widest(qsTr("Is now"), first.map(row => row.is)),
                // A long one has two lines.
                advice: table.advising ? Math.min(Math.round(Type.bodyPixels * 32), widest(qsTr("What to do"), seen.map(change => change.advice))) : 0
            }
        }
        readonly property real inner: Math.floor(table.width) - 2 * Type.padding - 2
        // In columns where they have room; what to do then stands in the last, or on a line under them.
        // The two values may be long, and then share what is left.
        readonly property real least: Math.round(Type.bodyPixels * 7)
        readonly property real narrowest: widths.path + widths.what + Math.min(widths.was, least) + Math.min(widths.is, least) + 3 * gap
        readonly property bool inColumns: inner >= narrowest
        readonly property bool wide: inner >= narrowest + (table.advising ? widths.advice + gap : 0)
        readonly property var columns: {
            const rest = inner - widths.path - widths.what - 3 * gap - (table.advising && wide ? widths.advice + gap : 0)
            // Neither is narrower than it wants to be while the other has room to give.
            const was = Math.floor(Math.min(widths.was, Math.max(rest - widths.is, rest / 2)))
            return { path: widths.path, what: widths.what, was: was, is: Math.floor(Math.min(widths.is, rest - was)) }
        }
    }
    FontMetrics { id: metrics; font: table.font }
    FontMetrics { id: captions; font.family: table.font.family; font.pointSize: Type.caption }

    component Words: Label {
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font: table.font
    }
    // A value may be a long list of names: two lines of it, and the whole where it is pointed at. What the device wants a person asked is a
    // sentence to be read, and short by its own rule (120 bytes): all of it.
    component Value: Words {
        id: value
        property bool whole: false
        maximumLineCount: whole ? 12 : 2
        elide: Text.ElideRight
        HoverHandler { id: over }
        ToolTip.visible: over.hovered && truncated
        ToolTip.text: text
    }

    Row {
        id: heads
        visible: own.inColumns
        x: 1 + Type.padding
        height: visible ? Type.rowHeight : 0
        spacing: own.gap
        Repeater {
            model: [[qsTr("Field"), own.columns.path], [qsTr("Changed"), own.columns.what], [qsTr("Was"), own.columns.was],
                    [qsTr("Is now"), own.columns.is], [table.advising && own.wide ? qsTr("What to do") : "", own.widths.advice]]
            Label {
                required property var modelData
                required property int index
                objectName: "changesHead" + index
                width: modelData[1]
                height: heads.height
                text: modelData[0]
                font.pointSize: Type.caption
                color: Theme.textMuted
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
    Rectangle {
        visible: heads.visible
        x: 1
        y: heads.height
        width: parent.width - 2
        height: 1
        color: Theme.outlineVariant
    }
    ListView {
        id: list
        objectName: "changesList"
        x: 1
        y: 1 + heads.height
        width: parent.width - 2
        // Many scroll, and what stands under the table stays in sight; the half row at the edge says that there are more.
        // One more than fits is shown too: it takes hardly more than the half of it.
        readonly property int most: Math.round(Type.rowHeight * (own.wide || !table.advising && own.inColumns ? 8.5 : 12.5))
        height: contentHeight <= most + 1.5 * Type.rowHeight ? contentHeight : most
        clip: contentHeight > height
        model: own.rows
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: contentHeight > height
        keyNavigationEnabled: false
        Keys.onUpPressed: bar.decrease()
        Keys.onDownPressed: bar.increase()
        Accessible.role: Accessible.List
        Accessible.name: qsTr("What changed")
        ScrollBar.vertical: ScrollBar { id: bar; stepSize: list.contentHeight > 0 ? Type.rowHeight / list.contentHeight : 0 }
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property var change: modelData.change
            // The two orders of a struct's members, where there is no column for them.
            readonly property bool orders: !own.inColumns && change.what === "order"
            width: ListView.view.width
            implicitHeight: Math.max(Type.rowHeight, cells.implicitHeight + 2 * Type.tight)
            color: index % 2 ? Theme.surfaceAlternate : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: table.advising && change.advice.length > 0 ? qsTr("%1. %2.").arg(change.text).arg(change.advice) : change.text
            Accessible.description: change.was.length > 0 && change.is.length > 0 ? qsTr("was %1, is %2 now").arg(change.was).arg(change.is) : ""

            Rectangle {
                objectName: "changesParted"
                visible: row.modelData.parted
                width: parent.width
                height: 1
                color: Theme.outline
            }
            GridLayout {
                id: cells
                x: Type.padding
                width: parent.width - 2 * Type.padding
                anchors.verticalCenter: parent.verticalCenter
                columns: own.wide ? 5 : own.inColumns ? 4 : 2
                columnSpacing: own.gap
                rowSpacing: 0

                PathLabel {
                    objectName: "changesPath"
                    path: row.change.path.length > 0 ? row.change.path : qsTr("The whole device")
                    font: table.font
                    // One that has not even a line to itself is cut in its middle, and hovered.
                    Layout.preferredWidth: own.inColumns ? own.columns.path : implicitWidth
                    Layout.fillWidth: !own.inColumns
                    Layout.alignment: Qt.AlignTop
                }
                Words {
                    objectName: "changesWhat"
                    text: own.called(row.change.what)
                    Layout.preferredWidth: own.inColumns ? own.columns.what : implicitWidth
                    Layout.alignment: Qt.AlignTop
                }
                Value {
                    objectName: "changesWas"
                    whole: row.change.what === "ask"
                    visible: own.inColumns || row.orders && row.change.was.length > 0
                    text: row.orders ? qsTr("was: %1").arg(row.change.was) : row.modelData.was || "\u2013"
                    color: Theme.textSecondary
                    Layout.fillWidth: !own.inColumns
                    Layout.preferredWidth: own.inColumns ? own.columns.was : -1
                    Layout.columnSpan: own.inColumns ? 1 : 2
                    Layout.alignment: Qt.AlignTop
                }
                Value {
                    objectName: "changesIs"
                    whole: row.change.what === "ask"
                    visible: own.inColumns || row.orders && row.change.is.length > 0
                    text: row.orders ? qsTr("is now: %1").arg(row.change.is) : row.modelData.is || "\u2013"
                    // The last of its line takes what is left of it: each then begins where its heading does.
                    Layout.fillWidth: !own.wide || !table.advising
                    Layout.preferredWidth: own.inColumns ? own.columns.is : -1
                    Layout.columnSpan: own.inColumns ? 1 : 2
                    Layout.alignment: Qt.AlignTop
                }
                Words {
                    objectName: "changesBoth"
                    visible: !own.inColumns && text.length > 0
                    text: own.both(row.modelData)
                    Layout.fillWidth: true
                    Layout.columnSpan: 2
                }
                Words {
                    objectName: "changesAdvice"
                    visible: table.advising
                    text: row.change.advice
                    color: row.change.weight === "minor" ? Theme.textPrimary : Theme.warning
                    Layout.fillWidth: true
                    Layout.columnSpan: own.wide ? 1 : own.inColumns ? 4 : 2
                    Layout.alignment: Qt.AlignTop
                }
            }
        }
    }
}
