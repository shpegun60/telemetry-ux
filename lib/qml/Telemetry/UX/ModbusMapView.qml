// The Modbus map codec's view (MB-1c): the map's header in words, then one
// row per served value - its address in both numberings, table, function
// codes, path, type, served type and scale, access, unit and range - with
// Copy for the whole table. A map made for another descriptor than the
// connected device's says so in the warning colour; one whose descriptor is
// not at hand shows its entries by their endpoint's ID and part. A Command's
// or a Service's parts (MB-1d) are rows of their own. MIT.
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
        "Address": 8, "Modicon": 8, "Table": 16, "Function codes": 10, "Path": 34, "Name": 12, "Type": 12,
        "Served": 8, "Scale": 7, "Registers": 9, "Access": 14, "Unit": 6, "Range": 20, "Default": 12,
        "Origin": 10, "Note": 30, "Endpoint ID": 11, "Part": 22, "Byte": 6
    })
    readonly property var widths: {
        const out = []
        const columns = view.decoded.columns
        for (let i = 0; i < columns.length; ++i)
            out.push(Math.ceil((view.characters[columns[i]] || 12) * metrics.averageCharacterWidth) + Type.groupSpacing)
        return out
    }
    readonly property real rowWidth: widths.reduce(function(sum, width) { return sum + width }, 0)

    FontMetrics { id: metrics; font.family: Type.fixedFamily; font.pointSize: Type.caption }

    ColumnLayout {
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
            visible: view.decoded.binding === "other"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            text: qsTr("This map belongs to another firmware: it names descriptor %1, not the connected device's. "
                       + "A master reading the device connected now may find other values at these addresses.")
                  .arg(view.decoded.fingerprintGroups)
            Accessible.role: Accessible.AlertMessage
        }
        Label {
            objectName: "modbusMapJoinProblem"
            visible: !view.decoded.joined
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: view.decoded.joinProblem
        }

        ListView {
            id: table
            objectName: "modbusMapRows"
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
                        model: view.decoded.columns
                        delegate: Label {
                            required property string modelData
                            required property int index
                            width: view.widths[index] || 0
                            elide: Text.ElideRight
                            font.pointSize: Type.caption
                            color: Theme.textSecondary
                            text: modelData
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
                        model: line.modelData
                        delegate: Label {
                            required property string modelData
                            required property int index
                            width: view.widths[index] || 0
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            font.family: Type.fixedFamily
                            font.pointSize: Type.caption
                            color: Theme.textPrimary
                            text: modelData
                            Accessible.ignored: true
                        }
                    }
                }
                TapHandler { onTapped: { table.currentIndex = line.index; table.forceActiveFocus() } }
            }
        }
    }
}
