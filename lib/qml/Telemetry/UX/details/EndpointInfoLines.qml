// The endpoint's facts above its table (DE-3): what it is in words, and where
// the device serves it in its Modbus map - one line when both fit, else two,
// each whole in its tooltip. For an array's table, a panel too narrow for the
// facts beside the table, and a host that does not say how wide its table may
// get. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: lines
    objectName: "endpointIdentity"
    property string info: ""
    property string idNote: ""
    property string help: ""
    property string modbus: ""
    property string modbusHelp: ""
    signal modbusMenuRequested()

    // The width its owner lays it out at, known before the layout sets it: the
    // height follows from it.
    property real available: width
    readonly property real gap: Type.columnGap * 2
    readonly property real infoWidth: Math.ceil(infoMetrics.advanceWidth) + 1
    readonly property bool oneLine: modbus.length > 0
        && infoWidth + gap + Math.ceil(modbusMetrics.advanceWidth) + 1 <= available
    readonly property real lineHeight: Math.ceil(lineMetrics.height)
    implicitHeight: modbus.length > 0 && !oneLine ? 2 * lineHeight : lineHeight
    FontMetrics { id: lineMetrics; font: selectionInfoLabel.font }
    TextMetrics { id: infoMetrics; font: selectionInfoLabel.font; text: lines.info }
    TextMetrics { id: modbusMetrics; font: modbusLineLabel.font; text: modbusLineLabel.text }
    Label {
        id: selectionInfoLabel
        objectName: "endpointSelectionInfo"
        width: lines.width
        textFormat: Text.PlainText
        elide: Text.ElideRight
        maximumLineCount: 1
        font.pointSize: Type.caption
        color: Theme.textMuted
        text: lines.info
        Accessible.name: text
        Accessible.description: lines.help
        HoverHandler { id: infoHover }
        PlainToolTip {
            objectName: "endpointSelectionInfoToolTip"
            delay: 700
            visible: infoHover.hovered && (selectionInfoLabel.truncated || lines.idNote.length > 0)
            text: lines.idNote.length > 0 ? lines.info + "\n" + lines.idNote : lines.info
        }
    }
    // Right-click copies it for a SCADA's configuration.
    Label {
        id: modbusLineLabel
        objectName: "endpointModbusLine"
        visible: lines.modbus.length > 0
        x: lines.oneLine ? lines.infoWidth + lines.gap : 0
        y: lines.oneLine ? 0 : lines.lineHeight
        width: lines.width - x
        textFormat: Text.PlainText
        elide: Text.ElideRight
        maximumLineCount: 1
        font.pointSize: Type.caption
        color: Theme.textMuted
        text: qsTr("Modbus %1").arg(lines.modbus)
        Accessible.name: text
        Accessible.description: lines.modbusHelp
        HoverHandler { id: modbusHover }
        PlainToolTip {
            delay: 700
            visible: modbusHover.hovered
            text: modbusLineLabel.text + "\n" + qsTr("Right-click to copy.")
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: lines.modbusMenuRequested()
        }
    }
}
