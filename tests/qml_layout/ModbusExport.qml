import QtQuick
import QtQuick.Controls
import Telemetry.UX

ApplicationWindow {
    width: 640
    height: 420
    visible: true
    color: Theme.surfaceWindow
    property alias dialog: exportDialog
    // The typed property: assigned a C++ object that derives from the facet
    // alone.
    ModbusExportDialog {
        id: exportDialog
        modbusMap: fixtureMap
    }
}
