// What is asked before a copy goes to the device, and after a write that did not end well: the words of FilesQuestion. MIT.
import QtQml
import Telemetry
import "FilesPanels.js" as Panels

QtObject {
    id: write
    // TelemetryFiles' question, of the kind "write".
    property var it: ({})
    readonly property string name: it.name || ""
    readonly property string after: it.after || ""
    // Not the copy was on its way then, but what the device had before: that goes on, and the copy only where it is asked for by its name.
    readonly property bool back: it.back === true
    // Its name or its id; else where it is, which is no name of a device.
    readonly property string to: it.device ? it.device : it.place ? qsTr("the device on %1").arg(it.place) : qsTr("the device")
    readonly property string title: after === "changed" ? (it.unsure ? qsTr("The device's %1 is not the one that was read").arg(name) : qsTr("The device's %1 has changed").arg(name))
                                  : after === "partial" ? (back ? qsTr("Putting back %1 stopped part way").arg(name) : qsTr("Writing %1 stopped part way").arg(name))
                                  : after === "unchecked" ? (back ? qsTr("%1 was put back and not checked").arg(name) : qsTr("%1 was written and not checked").arg(name))
                                  : after === "unkept" ? (back ? qsTr("%1 was put back and may be lost").arg(name) : qsTr("%1 was written and may be lost").arg(name))
                                  : after === "differs" ? (back ? qsTr("%1 was put back and reads back different").arg(name) : qsTr("%1 was written and reads back different").arg(name))
                                  : back ? Panels.fill(qsTr("Put back the %1 that %2 had before?"), name, to)
                                  : Panels.fill(qsTr("Write your copy of %1 to %2?"), name, to)
    // How it ended, as Transfers has it: a sentence, with its full stop.
    readonly property string why: it.why ? (it.why.endsWith(".") ? it.why : it.why + ".") : ""
    // To whom, once more and whole: the title gives way where it is narrow.
    readonly property string whole: Panels.fill(qsTr("The whole file, %1, goes to %2, as %3."), it.sizeText || "", it.device && it.place ? Panels.fill(qsTr("%1 (%2)"), it.device, it.place) : to, it.path || "")
    // Each write keeps one, and nobody but a person takes them away: so it is said what they take.
    readonly property string kept: {
        const count = it.kept ? it.kept.count : 0
        return count === 0 ? qsTr("What the device has now is kept on this computer.")
             : count === 1 ? qsTr("What the device has now is kept on this computer, beside 1 earlier file of it, %1.").arg(it.keptText)
                           : Panels.fill(qsTr("What the device has now is kept on this computer, beside %1 earlier files of it, %2 together."), Number(count).toLocaleString(Qt.locale(), "f", 0), it.keptText)
    }
    readonly property string words: {
        const all = []
        if (it.since)
            all.push(qsTr("Your copy was changed after you answered."))
        if (after === "changed") {
            all.push(it.readAt ? qsTr("It is another one than your copy was read from at %1.").arg(Panels.timeText(it.readAt)) : qsTr("It is another one than your copy was read from."),
                     back ? qsTr("Putting back puts what the device had before in its place.") : qsTr("Writing puts your copy in its place."), kept)
        } else if (after === "partial") {
            all.push(why, it.before ? qsTr("What it had before is kept on this computer.") : "")
        } else if (after === "unchecked" || after === "unkept" || after === "differs") {
            all.push(why, back ? qsTr("Put back again it is read back once more.") : qsTr("Written again it is read back once more."))
        } else if (back) {
            all.push(why, qsTr("What it had before is kept on this computer."))
        } else {
            all.push(after === "failed" ? why : "", differs, whole, kept)
        }
        if (it.other)
            all.push(qsTr("Your copy was changed since."))
        if (it.edited)
            all.push(qsTr("Your edits are saved on this computer first."))
        return all.filter(each => each.length > 0).join(" ")
    }
    readonly property string differs: {
        if (!it.known)
            return qsTr("What the device had is not known here, so nobody can say what is different.")
        const when = Panels.timeText(it.readAt), values = Panels.differs(it.difference)
        if (values.length > 0)
            return Panels.fill(it.written ? qsTr("%1, as it was written there at %2.") : qsTr("%1, as it was read at %2."), values, when)
        return it.changed === 1 ? (it.written ? qsTr("1 byte is different from what was written there at %1.") : qsTr("1 byte is different from the device's file as it was read at %1.")).arg(when)
                                : Panels.fill(it.written ? qsTr("%1 bytes are different from what was written there at %2.") : qsTr("%1 bytes are different from the device's file as it was read at %2."),
                                              Number(it.changed || 0).toLocaleString(Qt.locale(), "f", 0), when)
    }
    // The way on that loses nothing comes first and carries the accent. `opens`: the device's file, beside the copy.
    readonly property var answers: after === "changed" ? [{ text: qsTr("Open the device's file"), safe: true, opens: true, name: "filesQuestionOpen" },
                                                          back ? { text: qsTr("Put back anyway"), safe: false, how: TelemetryFiles.PutBack, name: "filesQuestionPutBack" }
                                                               : { text: qsTr("Write anyway"), safe: false, how: TelemetryFiles.Write, name: "filesQuestionWrite" }]
                                 : back ? [{ text: qsTr("Put it back again"), safe: true, how: TelemetryFiles.PutBack, name: "filesQuestionPutBack" },
                                           { text: qsTr("Write your copy"), safe: false, how: TelemetryFiles.Write, name: "filesQuestionWrite" }]
                                 : after === "partial" || after === "differs" ? [{ text: qsTr("Write again"), safe: true, how: TelemetryFiles.Write, name: "filesQuestionWrite" }]
                                                         .concat(it.before ? [{ text: qsTr("Put back what it had"), safe: false, how: TelemetryFiles.PutBack, name: "filesQuestionPutBack" }] : [])
                                 : [{ text: after.length > 0 ? qsTr("Write again") : qsTr("Write to the device"), safe: true, how: TelemetryFiles.Write, name: "filesQuestionWrite" }]
}
