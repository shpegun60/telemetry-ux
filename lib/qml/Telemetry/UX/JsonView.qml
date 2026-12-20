// The JSON codec's view: what the file holds at its top ("object, 12 keys"),
// and every value as a tree - name, value, type - in the file's own order.
// The tree opens with the top level only; an object's members and an array's
// elements are made when their row is opened, a long one as ranges of 256 -
// [0 … 255], [256 … 511], … - as Eclipse shows a long array. Find narrows the tree to what matches by name, path or
// value. Copy takes a value, a path, or a value exactly as the file writes it.
// MIT.
//
// FileViewer loads it with `decoded`, a JsonContent. An index is taken from
// the selection when it is used, never kept.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

FocusScope {
    id: view
    objectName: "jsonView"

    required property var decoded
    property var content: null

    readonly property real valueWidth: Math.min(320, Math.max(140, width * 0.35))
    readonly property real typeWidth: Math.min(180, Math.max(100, width * 0.2))
    readonly property bool typeShown: width >= 520
    property alias findText: decodedTree.findText

    function focusContent() { decodedTree.focusContent() }
    function openFind() { decodedTree.openFind() }
    function current() { return decodedTree.current() }
    // A value alone; an object or an array as the file writes it.
    function copyValue() {
        const value = view.decoded.valueOf(view.current())
        Clipboard.setText(value.length > 0 ? value : view.decoded.jsonOf(view.current()))
    }

    RowMenu {
        id: nodeMenu
        objectName: "jsonMenu"
        letters: true
        property bool hasValue: false
        RowMenuItem {
            objectName: "jsonCopyValue"
            // A branch has no value of its own.
            offered: nodeMenu.hasValue
            text: qsTr("&Copy value\tCtrl+C")
            onTriggered: view.copyValue()
        }
        MenuItem {
            objectName: "jsonCopyPath"
            text: qsTr("Copy &path\tAlt+Shift+C")
            enabled: decodedTree.hasCurrent
            onTriggered: decodedTree.copyPath()
        }
        MenuItem {
            objectName: "jsonCopyJson"
            text: qsTr("Copy as &JSON\tCtrl+Shift+C")
            enabled: decodedTree.hasCurrent
            onTriggered: Clipboard.setText(view.decoded.jsonOf(view.current()))
        }
        MenuItem {
            objectName: "jsonCopyRow"
            text: qsTr("Copy &row")
            enabled: decodedTree.hasCurrent
            onTriggered: Clipboard.setText(view.decoded.rowOf(view.current()))
        }
        RowMenuSeparator {}
        MenuItem {
            objectName: "jsonCopyAll"
            text: qsTr("Copy the &whole file")
            onTriggered: Clipboard.setText(view.decoded.jsonOfAll())
        }
        onClosed: decodedTree.focusContent()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Type.tight

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.padding
            Label {
                text: qsTr("JSON")
                color: Theme.textPrimary
                font.weight: Type.headingWeight
            }
            Label {
                objectName: "jsonSummary"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
            }
        }

        DecodedTreeView {
            id: decodedTree
            decoded: view.decoded
            prefix: "json"
            model: view.decoded.nodes
            findPlaceholder: qsTr("Find by name, path or value (Ctrl+F)")
            findName: qsTr("Find by name, path or value")
            menu: nodeMenu
            valued: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            onCopyRequested: view.copyValue()
            onSubtreeCopyRequested: Clipboard.setText(view.decoded.jsonOf(view.current()))

            // The columns' titles, at the rows' widths.
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Type.padding
                Layout.rightMargin: Type.padding
                spacing: Type.padding
                Label { Layout.fillWidth: true; text: qsTr("Name"); font.pointSize: Type.caption; color: Theme.textSecondary }
                Label {
                    objectName: "jsonValueHeading"
                    Layout.preferredWidth: 10 + view.valueWidth
                    leftPadding: Type.groupSpacing
                    text: qsTr("Value")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
                // The rows' wider gap before Type, gone with it.
                Item { visible: view.typeShown; Layout.preferredWidth: 8 }
                Label {
                    visible: view.typeShown
                    Layout.preferredWidth: view.typeWidth
                    text: qsTr("Type")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
            }

            // The Values tree's row: name, value, type; a range like any row.
            delegate: ValuesRow {
                guide: decodedTree.guide
                valueWidth: view.valueWidth
                typeWidth: view.typeWidth
                typeShown: view.typeShown
                onContextMenuRequested: function(index, x, y) { decodedTree.openMenu(index, this, x, y) }
            }
        }
    }
}
