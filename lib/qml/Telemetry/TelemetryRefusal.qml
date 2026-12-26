// Another firmware than the one this program has types for: what changed in it, what the next
// build says of each change, and Save, which puts the new description into the project. MIT.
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
        // Taken once for each device that was refused: the session tells of its state more often.
        property string taken: ""
        property var device: ({})
        property var rows: []
        // Those that build and may be wrong afterwards: told by the build, and not told.
        property int warned: 0
        property int silent: 0
        property string failed: ""

        readonly property string firmware: device.firmware ? qsTr("firmware %1").arg(device.firmware) : ""
        readonly property real room: Math.floor(refusal.availableWidth)

        function take() {
            const session = refusal.session
            const now = session && session.refused ? session.device : {}
            const key = session && session.refused ? [session.types, now.name, now.firmware, now.fingerprint].join("\n") : ""
            if (key === taken)
                return
            taken = key
            device = now
            failed = ""
            const all = !session || !session.refused || session.otherDevice ? []
                : session.changes.map(change => ({ change: change, after: after(change) }))
            warned = all.filter(row => row.after.told && row.after.wrong).length
            silent = all.filter(row => !row.after.told && row.after.wrong).length
            // What has to be looked at first, then what the build finds, then what asks for nothing.
            rows = [].concat(...[0, 1, 2].map(place => all.filter(row => row.after.place === place)))
        }
        // What the next build does about a change. told: it warns, with the file and the line, where
        // the program uses the value; wrong: the program is made all the same, and may be wrong.
        // The heading of the column says what a warning is; on a line of its own (whole) the words do.
        function after(change) {
            switch (change.what) {
            case "unit": case "range":
                return { place: 0, told: true, wrong: true, words: qsTr("Builds, but may be wrong now: a warning"),
                         whole: qsTr("Builds, but may be wrong now: a warning with file and line") }
            case "gone": case "type": case "access":
                return { place: 1, told: true, wrong: false, words: qsTr("A warning, or in C++ an error"),
                         whole: qsTr("A warning with file and line, or in C++ an error") }
            case "added":
                return { place: 2, told: false, wrong: false, words: qsTr("Nothing to do") }
            case "order":
                // Of the whole device it is nothing; a struct may be written in C++ by its order.
                if (change.path.length === 0)
                    return { place: 2, told: false, wrong: false, words: qsTr("Nothing to do") }
            }
            return { place: 0, told: false, wrong: true, words: qsTr("Builds, and nothing is printed: look yourself") }
        }
        function called(what) {
            switch (what) {
            case "added": return qsTr("New")
            case "gone": return qsTr("Gone")
            case "type": return qsTr("Type")
            case "access": return qsTr("Access")
            case "unit": return qsTr("Unit")
            case "range": return qsTr("Range")
            case "step": return qsTr("Step")
            case "default": return qsTr("Default")
            case "order": return qsTr("Order")
            }
            return qsTr("Other")
        }
        // Both values on one line of their own.
        function both(change) {
            return change.what === "gone" ? qsTr("was %1").arg(change.was) : change.what === "added" ? qsTr("is %1").arg(change.is)
                : change.was.length === 0 && change.is.length === 0 ? ""
                : qsTr("was %1, is %2 now").arg(change.was || qsTr("none")).arg(change.is || qsTr("none"))
        }
        function save() {
            failed = refusal.session.saveDescription()
            // The button is gone, and with it the place the keys were at.
            if (failed.length === 0)
                said.forceActiveFocus(Qt.OtherFocusReason)
        }

        // The columns, each as wide as its words want to be, over the rows a person sees first.
        readonly property int gap: Type.columnGap
        readonly property var widths: {
            void refusal.font
            const seen = rows.slice(0, 200)
            const widest = (title, texts) => Math.ceil(Math.max(captions.advanceWidth(title), ...texts.map(text => metrics.advanceWidth(text)))) + 2
            return {
                path: widest(qsTr("Field"), seen.map(row => row.change.path)),
                what: widest(qsTr("Changed"), seen.map(row => called(row.change.what))),
                was: widest(qsTr("Was"), seen.map(row => row.change.was)),
                is: widest(qsTr("Is now"), seen.map(row => row.change.is)),
                after: building ? widest(qsTr("When you build (a warning names file and line)"), seen.map(row => row.after.words)) : 0
            }
        }
        readonly property real inner: room - 2 * Type.padding - 2
        // In columns where they have room; what the build does then stands in the last, or on a line under them.
        // The two values may be long, and then share what is left.
        readonly property real least: Math.round(Type.bodyPixels * 7)
        readonly property real narrowest: widths.path + widths.what + Math.min(widths.was, least) + Math.min(widths.is, least) + 3 * gap
        readonly property bool inColumns: inner >= narrowest
        readonly property bool wide: inner >= narrowest + (building ? widths.after + gap : 0)
        readonly property var columns: {
            const rest = inner - widths.path - widths.what - 3 * gap - (building && wide ? widths.after + gap : 0)
            // Neither is narrower than it wants to be while the other has room to give.
            const was = Math.floor(Math.min(widths.was, Math.max(rest - widths.is, rest / 2)))
            return { path: widths.path, what: widths.what, was: was, is: Math.floor(Math.min(widths.is, rest - was)) }
        }
    }
    FontMetrics { id: metrics; font: refusal.font }
    FontMetrics { id: captions; font.family: refusal.font.family; font.pointSize: Type.caption }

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
                : !own.building ? qsTr("This program works with only the firmware it was built for. Take a newer version of the program, or put that firmware back into the device and connect again.")
                : ""
        }
        Words {
            objectName: "refusalSummary"
            visible: own.rows.length > 0
            text: (own.rows.length === 1 ? qsTr("1 change in %1.") : qsTr("%L1 changes in %2.").arg(own.rows.length)).arg(own.firmware || qsTr("this device"))
                  + " " + qsTr("None of its values was read or changed.")
        }
        Rectangle {
            id: table
            objectName: "refusalChanges"
            visible: own.rows.length > 0
            Layout.fillWidth: true
            implicitHeight: list.y + list.height + 1
            color: Theme.surfaceWindow
            border.width: list.activeFocus ? 2 : 1
            border.color: list.activeFocus ? Theme.focusRing : Theme.outlineVariant
            radius: Type.radius

            Row {
                id: heads
                visible: own.inColumns
                x: 1 + Type.padding
                height: visible ? Type.rowHeight : 0
                spacing: own.gap
                Repeater {
                    model: [[qsTr("Field"), own.columns.path], [qsTr("Changed"), own.columns.what], [qsTr("Was"), own.columns.was],
                            [qsTr("Is now"), own.columns.is], [own.building && own.wide ? qsTr("When you build (a warning names file and line)") : "", own.widths.after]]
                    Label {
                        required property var modelData
                        required property int index
                        objectName: "refusalHead" + index
                        width: modelData[1]
                        height: heads.height
                        text: modelData[0]
                        font.pointSize: Type.caption
                        color: Theme.textMuted
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
            Rectangle {
                visible: heads.visible
                x: 1
                y: heads.height
                width: parent.width - 2
                height: 1
                color: Theme.outlineVariant
            }
            ListView {
                id: list
                objectName: "refusalList"
                x: 1
                y: 1 + heads.height
                width: parent.width - 2
                // Many scroll, and Save stays in sight; the half row at the edge says that there are more.
                height: Math.min(contentHeight, Math.round(Type.rowHeight * (own.wide || !own.building && own.inColumns ? 8.5 : 12.5)))
                clip: contentHeight > height
                model: own.rows
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: contentHeight > height
                keyNavigationEnabled: false
                Keys.onUpPressed: bar.decrease()
                Keys.onDownPressed: bar.increase()
                Accessible.role: Accessible.List
                Accessible.name: qsTr("What changed")
                ScrollBar.vertical: ScrollBar { id: bar; stepSize: list.contentHeight > 0 ? Type.rowHeight / list.contentHeight : 0 }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var change: modelData.change
                    readonly property var after: modelData.after
                    width: ListView.view.width
                    implicitHeight: Math.max(Type.rowHeight, cells.implicitHeight + 2 * Type.tight)
                    color: index % 2 ? Theme.surfaceAlternate : "transparent"
                    Accessible.role: Accessible.ListItem
                    Accessible.name: own.building ? qsTr("%1. %2.").arg(change.text).arg(after.whole ?? after.words) : change.text

                    GridLayout {
                        id: cells
                        x: Type.padding
                        width: parent.width - 2 * Type.padding
                        anchors.verticalCenter: parent.verticalCenter
                        columns: own.wide ? 5 : own.inColumns ? 4 : 2
                        columnSpacing: own.gap
                        rowSpacing: 0

                        PathLabel {
                            objectName: "refusalPath"
                            path: row.change.path.length > 0 ? row.change.path : qsTr("The whole device")
                            font: refusal.font
                            // One that has not even a line to itself is cut in its middle, and hovered.
                            Layout.preferredWidth: own.inColumns ? own.columns.path : implicitWidth
                            Layout.fillWidth: !own.inColumns
                            Layout.alignment: Qt.AlignTop
                        }
                        Label {
                            objectName: "refusalWhat"
                            text: own.called(row.change.what)
                            Layout.preferredWidth: own.inColumns ? own.columns.what : implicitWidth
                            Layout.alignment: Qt.AlignTop
                        }
                        Words {
                            objectName: "refusalWas"
                            visible: own.inColumns
                            text: row.change.was || "\u2013"
                            color: Theme.textSecondary
                            Layout.fillWidth: false
                            Layout.preferredWidth: own.columns.was
                            Layout.alignment: Qt.AlignTop
                        }
                        Words {
                            objectName: "refusalIs"
                            visible: own.inColumns
                            text: row.change.is || "\u2013"
                            // The last of its line takes what is left of it: each then begins where its heading does.
                            Layout.fillWidth: !own.wide || !own.building
                            Layout.preferredWidth: own.columns.is
                            Layout.alignment: Qt.AlignTop
                        }
                        Words {
                            objectName: "refusalBoth"
                            visible: !own.inColumns && text.length > 0
                            text: own.both(row.change)
                            Layout.columnSpan: 2
                        }
                        Words {
                            objectName: "refusalAfter"
                            visible: own.building
                            text: own.wide ? row.after.words : row.after.whole ?? row.after.words
                            color: row.after.wrong ? Theme.warning : Theme.textSecondary
                            Layout.columnSpan: own.wide ? 1 : own.inColumns ? 4 : 2
                            Layout.alignment: Qt.AlignTop
                        }
                    }
                }
            }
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
                    text: [qsTr("Close this program and build it again, where you built it before."),
                           own.warned === 0 ? "" : own.warned === 1 ? qsTr("1 of the changes builds but may be wrong: the build prints a warning for each place.")
                                                 : qsTr("%L1 of the %L2 changes build but may be wrong: the build prints a warning for each place.").arg(own.warned).arg(own.rows.length),
                           own.silent === 0 ? "" : qsTr("It prints nothing for %L1 more: look yourself.").arg(own.silent)].filter(text => text.length > 0).join(" ")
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
