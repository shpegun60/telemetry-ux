// A value's properties beside its row (Alt+Enter, or Properties in its menu):
// what its device declares - the path with Copy, the type and access, the
// unit, the range, the step, the default, and a reading past the range in the
// warning colour after its glyph (VL-3g, the designer's spec of 12 December
// 2026), and where a Modbus master reads it when the device publishes a map
// (MB-1c). Rows the device does not declare are left out. Non-modal, no actions;
// Esc closes it and the keyboard goes back to the row. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: properties
    objectName: "valueProperties"
    padding: Type.groupSpacing
    // Whole inside the window: it may be wider than the pane it belongs to,
    // and then goes over the pane beside it; a window narrower still cuts the
    // path and the facts, never Copy.
    margins: Type.padding
    width: Math.min(implicitWidth, (Overlay.overlay ? Overlay.overlay.width : implicitWidth) - 2 * margins)
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    // {path, typeText, accessWords, unit, range, step, defaultWords, modbus, beyondWords};
    // nameOnly: path is a name to read (a reply's value), not one to copy.
    property var value: ({})
    readonly property string words: [value.path || "", value.typeText || "", value.unit || "", value.range || "",
                                     value.step || "", value.defaultWords || "", value.modbus || "", value.beyondWords || ""]
        .filter(function(part) { return part.length > 0 }).join("\n")

    signal closedBack()
    onClosed: closedBack()

    background: Item {
        Rectangle {
            x: 2
            y: 3
            width: parent.width
            height: parent.height
            radius: Type.radius + 1
            color: Qt.rgba(0, 0, 0, 0.35)
        }
        Rectangle {
            anchors.fill: parent
            color: Theme.surface
            border.color: Theme.outline
            border.width: 1
            radius: Type.radius + 1
        }
    }

    component Name: Label {
        color: Theme.textSecondary
        font.pointSize: Type.caption
    }
    component Fact: Label {
        Layout.fillWidth: true
        Layout.maximumWidth: 360
        elide: Text.ElideRight
        textFormat: Text.PlainText
        font.family: Type.fixedFamily
        color: Theme.textPrimary
    }

    contentItem: GridLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Properties of %1").arg(properties.value.path || "")
        Accessible.description: properties.words
        columns: 2
        columnSpacing: Type.groupSpacing
        rowSpacing: Type.spacing

        RowLayout {
            Layout.columnSpan: 2
            spacing: Type.padding
            Label {
                objectName: "valuePropertiesPath"
                Layout.fillWidth: true
                Layout.maximumWidth: 420
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                font.family: Type.fixedFamily
                font.weight: Type.headingWeight
                color: Theme.textPrimary
                text: properties.value.path || ""
            }
            LinkButton {
                objectName: "valuePropertiesCopy"
                visible: properties.value.nameOnly !== true
                tint: Theme.textSecondary
                text: qsTr("Copy")
                Accessible.name: qsTr("Copy the path")
                onClicked: Clipboard.setText(properties.value.path || "")
            }
        }
        Name { visible: (properties.value.typeText || "").length > 0; text: qsTr("Type") }
        Fact {
            objectName: "valuePropertiesType"
            visible: (properties.value.typeText || "").length > 0
            text: [properties.value.typeText || "", properties.value.accessWords || ""]
                .filter(function(part) { return part.length > 0 }).join(" · ")
        }
        Name { visible: (properties.value.unit || "").length > 0; text: qsTr("Unit") }
        Fact { objectName: "valuePropertiesUnit"; visible: text.length > 0; text: properties.value.unit || "" }
        Name { visible: (properties.value.range || "").length > 0; text: qsTr("Range") }
        Fact { objectName: "valuePropertiesRange"; visible: text.length > 0; text: properties.value.range || "" }
        Name { visible: (properties.value.step || "").length > 0; text: qsTr("Step") }
        Fact { objectName: "valuePropertiesStep"; visible: text.length > 0; text: properties.value.step || "" }
        Name { visible: (properties.value.defaultWords || "").length > 0; text: qsTr("Default") }
        Fact { objectName: "valuePropertiesDefault"; visible: text.length > 0; text: properties.value.defaultWords || "" }
        Name { visible: (properties.value.modbus || "").length > 0; text: qsTr("Modbus") }
        Fact {
            objectName: "valuePropertiesModbus"
            visible: text.length > 0
            elide: Text.ElideNone
            wrapMode: Text.Wrap
            text: properties.value.modbus || ""
        }
        RowLayout {
            Layout.columnSpan: 2
            visible: (properties.value.beyondWords || "").length > 0
            spacing: Type.spacing
            ErrorGlyph { color: Theme.warning }
            Label {
                objectName: "valuePropertiesBeyond"
                Layout.fillWidth: true
                Layout.maximumWidth: 400
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.warning
                text: properties.value.beyondWords || ""
            }
        }
    }
}
