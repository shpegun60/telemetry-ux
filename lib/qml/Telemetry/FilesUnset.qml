// A panel of the files whose line in the program lacks `files`: it says what to write, as code. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

ColumnLayout {
    id: unset
    property string type: ""
    spacing: Type.padding
    Label {
        objectName: "filesUnset"
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: Theme.textSecondary
        text: qsTr("This panel was not told whose files to show. The line in the program:")
    }
    CodeLine {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: unset.width
        code: unset.type + " { files: Device.files }"
    }
}
