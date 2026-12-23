// The Modbus map codec's view (MB-1c): the map's header in words, then one
// row per served value on the Viewer's table (TablePane) - its address in both
// numberings and its path stay at the left, then table, function codes, served
// type and scale, unit, range and note; the other columns are in the header's
// menu. A map made for another descriptor than the connected device's says so
// in the warning colour; one whose descriptor is not at hand shows its entries
// by their endpoint's ID and part. A Command's or a Service's parts (MB-1d)
// are rows of their own. Find, filter, sort, the funnel by table and access,
// selection and copies are the table's; Copy whole map gives every row and
// column in the map's own order. MIT.
//
// FileViewer loads it with `decoded`, a ModbusMapContent.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: view
    objectName: "modbusMapView"

    required property var decoded
    property var content: null

    function focusContent() { pane.focusContent() }
    function openFind() { pane.openFind() }

    // Characters each column is wide, by its title; others take 12.
    readonly property var characters: ({
        "Address": 8, "Modicon": 8, "Table": 16, "Function codes": 8, "Path": 34, "Name": 12, "Type": 12,
        "Served": 8, "Scale": 7, "Registers": 9, "Access": 14, "Unit": 6, "Range": 20, "Default": 12,
        "Origin": 10, "Note": 30, "Endpoint ID": 11, "Part": 22, "Byte": 6, "Decimal": 8
    })
    // The map's columns shown, in the user's order: indexes into its columns
    // and into every row of `decoded.rows`.
    readonly property var shownColumns: {
        const columns = view.decoded.columns
        const out = []
        // Decimal is the view's own column, not one of the map's.
        for (const column of pane.arranged) {
            const at = columns.indexOf(column.id)
            if (column.shown && at >= 0)
                out.push(at)
        }
        return out.length > 0 ? out : columns.map(function(title, i) { return i })
    }
    // Each of the map's columns: the user's width, else its characters.
    readonly property var widths: view.decoded.columns.map(function(title) {
        const column = pane.arranged.find(function(c) { return c.id === title })
        return column ? column.width : 0
    })
    readonly property real rowWidth: shownColumns.reduce(function(sum, column) { return sum + view.widths[column] }, 0)
    // The header's columns, left to right, as they stand now.
    readonly property var columnCells: pane.columnCells

    ColumnLayout {
        anchors.fill: parent
        spacing: Type.padding

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.padding
            Label {
                text: qsTr("Modbus map")
                color: Theme.textPrimary
                font.weight: Type.headingWeight
            }
            Label {
                id: summary
                objectName: "modbusMapSummary"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
                HoverHandler { id: summaryHover }
                ToolTip.visible: summaryHover.hovered && summary.truncated
                ToolTip.text: text
            }
            LinkButton {
                objectName: "modbusMapCopy"
                visible: !view.decoded.absent
                tint: Theme.textSecondary
                text: qsTr("Copy whole map")
                Accessible.name: qsTr("Copy the whole map as a table")
                onClicked: Clipboard.setText(view.decoded.text())
            }
        }

        // Made for another firmware's descriptor: its addresses are that
        // firmware's, so this comes first.
        Label {
            objectName: "modbusMapOtherDescriptor"
            visible: view.decoded.binding === "other" && !view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            color: Theme.warning
            text: qsTr("This map belongs to another firmware: it names descriptor %1, not the connected device's. "
                       + "A master reading the device connected now may find other values at these addresses.")
                  .arg(view.decoded.fingerprintGroups)
            Accessible.role: Accessible.AlertMessage
        }
        // An empty modbus.bin is no map, not a broken one (the SDK's ModbusMap.md): the
        // device's state, said in the ordinary secondary text, with no table.
        Label {
            objectName: "modbusMapAbsent"
            visible: view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            color: Theme.textSecondary
            text: qsTr("This device publishes no Modbus map")
            Accessible.role: Accessible.StaticText
        }
        Label {
            objectName: "modbusMapJoinProblem"
            visible: !view.decoded.joined && !view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: view.decoded.joinProblem
        }

        QtObject {
            id: mapRows
            readonly property var rows: view.decoded.table
        }
        TablePane {
            id: pane
            objectName: "modbusMapTable"
            visible: !view.decoded.absent
            focus: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            content: mapRows
            stay: 2
            orderWord: qsTr("address order")
            arrangementKey: "viewer.modbus"
            hiddenAtFirst: view.decoded.hiddenColumns
            columnCharacters: view.characters
            shortTitles: ({"Function codes": qsTr("FC")})
            namePrefix: "modbusMap"
            Accessible.name: qsTr("Modbus map, %1").arg(view.decoded.summary)
        }
        // Without a table the words stand at the top.
        Item {
            visible: view.decoded.absent
            Layout.fillHeight: true
        }
    }
}
