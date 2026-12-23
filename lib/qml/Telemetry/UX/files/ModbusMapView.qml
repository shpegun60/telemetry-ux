// The Modbus map codec's view (MB-1c): the map's header in words, then one
// row per served value - its address in both numberings, table, function
// codes, path, type, served type and scale, access, unit and range - with
// Copy for the whole table. A map made for another descriptor than the
// connected device's says so in the warning colour; one whose descriptor is
// not at hand shows its entries by their endpoint's ID and part. A Command's
// or a Service's parts (MB-1d) are rows of their own. The user moves, sizes
// and hides the columns from the header (CO-1); Copy keeps the map's own
// order. MIT.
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

    function focusContent() { table.forceActiveFocus() }

    // Characters each column is wide, by its title; others take 12.
    readonly property var characters: ({
        "Address": 8, "Modicon": 8, "Table": 16, "Function codes": 8, "Path": 34, "Name": 12, "Type": 12,
        "Served": 8, "Scale": 7, "Registers": 9, "Access": 14, "Unit": 6, "Range": 20, "Default": 12,
        "Origin": 10, "Note": 30, "Endpoint ID": 11, "Part": 22, "Byte": 6
    })
    // ---- CO-1: columns the user arranges (the client's doc/COLUMNS_IN_EVERY_VIEW.md) ----
    // The map's columns by their titles; any may be hidden but the first.
    ColumnArrangement {
        id: columnLayout
        objectName: "modbusMapColumnLayout"
        key: "viewer.modbus"
        columns: view.decoded.columns.map(function(title, i) {
            return {id: title, title: title, kind: "text", optional: i > 0}
        })
    }
    // The map's columns shown, in the user's order: indexes into its columns
    // and into every row.
    readonly property var shownColumns: {
        void columnLayout.revision
        const columns = view.decoded.columns
        const out = []
        for (const id of columnLayout.order) {
            const at = columns.indexOf(id)
            if (at >= 0 && columnLayout.shownWhen(id, true))
                out.push(at)
        }
        return out.length > 0 ? out : columns.map(function(title, i) { return i })
    }
    // Each of the map's columns: the user's width, else its characters.
    readonly property var widths: {
        void columnLayout.revision
        const out = []
        const columns = view.decoded.columns
        for (let i = 0; i < columns.length; ++i) {
            const ems = columnLayout.widthEms(columns[i])
            out.push(ems > 0 ? Math.max(Type.groupSpacing * 2, Math.round(ems * Type.bodyPixels))
                             : Math.ceil((view.characters[columns[i]] || 12) * metrics.averageCharacterWidth) + Type.groupSpacing)
        }
        return out
    }
    readonly property real rowWidth: shownColumns.reduce(function(sum, column) { return sum + view.widths[column] }, 0)
    // The header's columns, left to right, from the row's left edge.
    readonly property var columnCells: {
        const out = []
        let x = 0
        for (const column of shownColumns) {
            const title = view.decoded.columns[column]
            const shown = title === "Function codes" ? qsTr("FC") : title
            out.push({id: title, x: x, width: widths[column], title: title, label: shown, movable: true, resizable: true,
                      min: Type.groupSpacing * 2})
            x += widths[column]
        }
        return out
    }

    FontMetrics { id: metrics; font.family: Type.fixedFamily; font.pointSize: Type.caption }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: Type.padding
        anchors.rightMargin: Type.padding
        spacing: Type.padding

        RowLayout {
            Layout.fillWidth: true
            spacing: Type.padding
            Label {
                text: qsTr("Modbus map")
                color: Theme.textPrimary
                font.weight: Type.headingWeight
            }
            Label {
                objectName: "modbusMapSummary"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
            }
            LinkButton {
                objectName: "modbusMapCopy"
                visible: !view.decoded.absent
                tint: Theme.textSecondary
                text: qsTr("Copy")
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
            wrapMode: Text.Wrap
            color: Theme.textSecondary
            text: qsTr("This device publishes no Modbus map")
            Accessible.role: Accessible.StaticText
        }
        Label {
            objectName: "modbusMapJoinProblem"
            visible: !view.decoded.joined && !view.decoded.absent
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: view.decoded.joinProblem
        }

        ListView {
            id: table
            objectName: "modbusMapRows"
            visible: !view.decoded.absent
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: view.decoded.rows
            contentWidth: view.rowWidth
            flickableDirection: Flickable.HorizontalAndVerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            headerPositioning: ListView.OverlayHeader
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            Accessible.role: Accessible.Table
            Accessible.name: qsTr("Modbus map, %1").arg(view.decoded.summary)
            ScrollBar.vertical: ScrollBar {}
            ScrollBar.horizontal: ScrollBar {}

            header: Rectangle {
                z: 2
                width: Math.max(table.width, view.rowWidth)
                height: headerRow.implicitHeight + Type.tight * 2
                color: Theme.surface
                Row {
                    id: headerRow
                    y: Type.tight
                    Repeater {
                        model: view.shownColumns
                        delegate: Label {
                            id: heading
                            required property int modelData
                            readonly property string title: view.decoded.columns[modelData]
                            objectName: "modbusMapTitle_" + title
                            width: view.widths[modelData] || 0
                            elide: Text.ElideRight
                            font.pointSize: Type.caption
                            color: Theme.textSecondary
                            // "FC", as Details' Modbus line has it: the codes are
                            // short, and the room is the path's. The column's
                            // menu, the copy and the exports name it whole.
                            text: title === "Function codes" ? qsTr("FC") : title
                            HoverHandler { id: headingHover }
                            PlainToolTip {
                                visible: headingHover.hovered && (heading.truncated || heading.text !== heading.title)
                                text: heading.title
                                delay: 700
                            }
                        }
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.outlineVariant }
            }

            delegate: Rectangle {
                id: line
                required property var modelData
                required property int index
                width: Math.max(table.width, view.rowWidth)
                height: cells.implicitHeight + Type.tight
                color: ListView.isCurrentItem && table.activeFocus ? Theme.stateSelected
                       : index % 2 === 1 ? Theme.surfaceAlternate : "transparent"
                Accessible.role: Accessible.Row
                Accessible.name: line.modelData.join(", ")
                Row {
                    id: cells
                    y: Type.tight / 2
                    Repeater {
                        model: view.shownColumns
                        delegate: Label {
                            required property int modelData
                            objectName: "modbusMapCell_" + view.decoded.columns[modelData]
                            width: view.widths[modelData] || 0
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            font.family: Type.fixedFamily
                            font.pointSize: Type.caption
                            color: Theme.textPrimary
                            text: line.modelData[modelData] || ""
                            Accessible.ignored: true
                        }
                    }
                }
                TapHandler { onTapped: { table.currentIndex = line.index; table.forceActiveFocus() } }
            }
        }
    }

    // Over the map's header strip, beside the list rather than in it - the
    // list's own flick would take the drags: drag a gap to size a column, a
    // title to move it, right-click for the columns and Reset; one Tab stop.
    // As tall as the list, so the resize guide shows over the rows; clipped to
    // it, so the columns scrolled away take no clicks.
    Item {
        x: content.x + table.x
        y: content.y + table.y
        width: table.width
        height: table.height
        clip: true
        ColumnHeader {
            objectName: "modbusMapColumnHeader"
            x: (table.headerItem ? table.headerItem.x : 0) - table.contentX
            width: Math.max(table.width, view.rowWidth)
            height: table.headerItem ? table.headerItem.height : 0
            layout: columnLayout
            cells: view.columnCells
            gap: 0
            scrolls: true
            guideHeight: table.height
            onLeave: table.forceActiveFocus()
        }
    }
}
