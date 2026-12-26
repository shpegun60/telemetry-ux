// Another firmware than the one this program has types for: what changed in it, what each change
// asks of whoever builds the program, and Save, which puts the new description into the project. MIT.
//
//   TelemetryRefusal { session: dev; Layout.fillWidth: true }
//
// A TelemetryConnectionBar has one inside. A program without the bar puts this where its problem
// stands; it is not there while nothing is refused (TelemetrySession.refused).
//
// - Save is there in a Debug build alone, for that knows the project's folder. Any other says
//   what a person who was given the program can do.
// - Another product is called so: nothing of it is shown or saved.
//
// May still change.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

ThemedPane {
    id: refusal
    property TelemetrySession session: null

    visible: own.refused
    padding: 0
    background: null
    font.pointSize: Type.body
    implicitWidth: Math.round(Type.bodyPixels * 40)

    onSessionChanged: own.take()
    Component.onCompleted: own.take()
    Connections {
        target: refusal.session
        function onStateChanged() { own.take() }
    }

    QtObject {
        id: own
        readonly property bool refused: !!refusal.session && refusal.session.refused
        readonly property bool another: refused && refusal.session.otherDevice
        // Whether whoever sees this can build the program: a Debug build knows its project.
        readonly property bool building: refused && refusal.session.descriptionFile.length > 0
        // Its project has several descriptions, and the session did not see which this device was held to.
        readonly property bool unsure: building && rows.length > 0 && !refusal.session.savable && !refusal.session.saved
        // Taken once for each device that was refused: the session tells of its state more often.
        property string taken: ""
        property var device: ({})
        property var rows: []
        property string failed: ""

        readonly property string firmware: device.firmware ? qsTr("firmware %1").arg(device.firmware) : ""
        readonly property real room: Math.floor(refusal.availableWidth)

        function take() {
            const session = refusal.session
            const now = session && session.refused ? session.device : {}
            const key = session && session.refused ? [now.builtFor, now.name, now.firmware, now.fingerprint].join("\n") : ""
            if (key === taken)
                return
            taken = key
            device = now
            failed = ""
            rows = session && session.refused && !session.otherDevice ? Array.from(session.changes) : []
        }
        function save() {
            failed = refusal.session.saveDescription()
            // The button is gone, and with it the place the keys were at.
            if (failed.length === 0)
                said.forceActiveFocus(Qt.OtherFocusReason)
        }
    }

    component Words: Label {
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    contentItem: ColumnLayout {
        spacing: Type.padding

        Words {
            id: said
            objectName: "refusalProblem"
            text: own.refused ? refusal.session.problem : ""
            color: Theme.warning
            font.weight: Type.headingWeight
            Accessible.role: Accessible.AlertMessage
        }
        Words {
            objectName: "refusalAdvice"
            visible: text.length > 0
            text: !own.refused ? ""
                : own.another ? qsTr("This program works with only the device it was built for. Connect to that one, at its own address or port.")
                : own.unsure ? qsTr("Connect again to save its description: this program has several, and which of them this one was compared with is not known.")
                : !own.building ? qsTr("This program works with only the firmware it was built for. Take a newer version of the program, or put that firmware back into the device and connect again.")
                : ""
        }
        Words {
            objectName: "refusalSummary"
            visible: own.rows.length > 0
            text: (own.rows.length === 1 ? qsTr("1 change in %1.") : qsTr("%L1 changes in %2.").arg(own.rows.length)).arg(own.firmware || qsTr("this device"))
                  + " " + qsTr("None of its values was read or changed.")
        }
        TelemetryChangesTable {
            objectName: "refusalChanges"
            visible: own.rows.length > 0
            changes: own.rows
            advising: own.building
            font: refusal.font
            Layout.fillWidth: true
        }
        GridLayout {
            visible: own.refused && refusal.session.savable
            columns: own.room < Type.bodyPixels * 36 ? 1 : 2
            columnSpacing: Type.groupSpacing
            rowSpacing: Type.padding
            Layout.fillWidth: true

            Button {
                objectName: "refusalSave"
                text: own.failed.length > 0 ? qsTr("Try again") : qsTr("Save the new description")
                highlighted: true
                Layout.alignment: Qt.AlignTop
                onClicked: own.save()
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                Accessible.description: replaces.text
            }
            Words {
                id: replaces
                objectName: "refusalReplaces"
                text: own.building ? qsTr("Replaces %1 and no other file.").arg(refusal.session.descriptionFile) + " "
                    + (own.firmware.length > 0 ? qsTr("The program refuses %1 now; saved and built again, it refuses the one it was made for.").arg(own.firmware)
                                               : qsTr("The program refuses this device now; saved and built again, it refuses the one it was made for.")) : ""
                color: Theme.textSecondary
            }
        }
        Words {
            id: failure
            objectName: "refusalFailed"
            visible: text.length > 0
            text: own.failed
            color: Theme.error
            onVisibleChanged: if (visible) Accessible.announce(failure.text)
        }
        RowLayout {
            visible: own.refused && refusal.session.saved
            spacing: Type.groupSpacing
            Layout.fillWidth: true

            Label {
                text: "\u2713"
                color: Theme.success
                Layout.alignment: Qt.AlignTop
                Accessible.ignored: true
            }
            ColumnLayout {
                spacing: Type.tight
                Layout.fillWidth: true
                Words {
                    id: done
                    objectName: "refusalSaved"
                    text: own.building ? qsTr("Saved to %1").arg(refusal.session.descriptionFile) : ""
                    color: Theme.success
                    onVisibleChanged: if (visible) Accessible.announce(done.text + ". " + next.text)
                }
                Words {
                    id: next
                    objectName: "refusalNext"
                    text: qsTr("Close this program and build it again, in the same folder as before: only there the build shows each place to look at, with file and line.")
                }
            }
        }
        Words {
            objectName: "refusalFingerprints"
            visible: own.refused && !own.another && !!own.device.fingerprint && !!own.device.builtFor
            text: visible ? qsTr("Fingerprint of the description: %1 in this program, %2 in the device").arg(own.device.builtFor).arg(own.device.fingerprint) : ""
            font.pointSize: Type.caption
            color: Theme.textMuted
        }
    }
}
