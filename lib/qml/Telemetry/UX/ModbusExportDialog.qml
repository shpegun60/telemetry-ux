// The device's Modbus map saved as a file for whoever configures the SCADA
// (MB-1c; the SDK's doc/ModbusMap.md): an Excel workbook, a sheet per table,
// or CSV, one row per value. The scope is the row right-clicked or the whole
// device; the format stays for the next export, so a repeat export is a
// right click and Save, and a host may keep it across runs. A host may set
// the folder the file dialog opens in - the project's, when one is open.
// Telemetry never speaks Modbus. MIT.
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "modbusExportDialog"
    // The map to export: a ModbusMap - provider.modbusMap for a connected device,
    // a ModbusMapFile's map for the copy a project keeps.
    property var modbusMap: null
    // The path in the one grammar ("power/metrology", "device/Config"); "" is
    // the whole device.
    property string scope: ""
    // Where the file dialog opens; the user's documents unless a host says.
    property url folder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
    // "xlsx" or "csv", kept from one export to the next.
    property string format: "xlsx"
    // The last save's words: where it went, or why it did not.
    property string outcome: ""
    readonly property bool usable: modbusMap !== null && modbusMap !== undefined
                                   && typeof modbusMap.values === "function"
    readonly property int values: {
        void (modbusMap ? modbusMap.state : "")
        return usable ? modbusMap.values(scope) : 0
    }

    signal exported(var result)

    // Opens the dialog for a scope ("" the whole device).
    function exportTo(path) {
        scope = path
        outcome = ""
        open()
    }
    // Writes the file the user chose (a check passes its own); the map's
    // answer. A failure opens the dialog again with the reason.
    function save(file) {
        const result = usable ? modbusMap.save(scope, file, format)
                              : ({ saved: false, error: qsTr("There is no device to export from.") })
        outcome = result.saved === true ? qsTr("Saved %1 values to %2.").arg(result.values).arg(result.path)
                                        : (result.error || "")
        exported(result)
        if (result.saved !== true)
            open()
        return result
    }

    title: scope.length > 0 ? qsTr("Export Modbus Map of \"%1\"").arg(scope) : qsTr("Export Modbus Map")
    modal: true
    // A width of its own: the wrapped lines below take it, and the dialog's
    // implicit width never waits on them (a binding loop in a style that sizes
    // a dialog by its content).
    width: Math.max(320, Math.min(520, (parent ? parent.width : 520) - 32))
    anchors.centerIn: Overlay.overlay
    padding: Type.groupSpacing
    onAccepted: saveDialog.open()

    contentItem: ColumnLayout {
        spacing: Type.spacing
        Label {
            objectName: "modbusExportSummary"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textSecondary
            text: dialog.values === 0 ? qsTr("The device's Modbus map serves nothing here.")
                : [dialog.values === 1 ? qsTr("1 value") : qsTr("%1 values").arg(dialog.values),
                   dialog.usable ? dialog.modbusMap.summary : ""]
                  .filter(function(part) { return part.length > 0 }).join(" · ")
        }
        ButtonGroup { id: formats }
        RadioButton {
            objectName: "modbusExportExcel"
            ButtonGroup.group: formats
            text: qsTr("Excel workbook, a sheet per table")
            checked: dialog.format !== "csv"
            onToggled: if (checked) dialog.format = "xlsx"
        }
        RadioButton {
            objectName: "modbusExportCsv"
            ButtonGroup.group: formats
            text: qsTr("CSV, one row per value")
            checked: dialog.format === "csv"
            onToggled: if (checked) dialog.format = "csv"
        }
        Label {
            objectName: "modbusExportOutcome"
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textPrimary
            text: dialog.outcome
        }
    }

    footer: DialogButtonBox {
        Button {
            objectName: "modbusExportSave"
            text: qsTr("Save…")
            enabled: dialog.values > 0
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button {
            objectName: "modbusExportCancel"
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }

    FileDialog {
        id: saveDialog
        objectName: "modbusExportFileDialog"
        title: dialog.title
        fileMode: FileDialog.SaveFile
        currentFolder: dialog.folder
        selectedFile: dialog.usable
                      ? dialog.folder.toString() + "/" + dialog.modbusMap.exportName(dialog.format) : ""
        nameFilters: dialog.format === "csv" ? [qsTr("Comma-separated values (*.csv)")]
                                             : [qsTr("Excel workbook (*.xlsx)")]
        defaultSuffix: dialog.format === "csv" ? "csv" : "xlsx"
        onAccepted: dialog.save(selectedFile)
    }
}
