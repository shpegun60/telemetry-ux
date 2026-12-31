// What a program that records does now, for the panel of what it recorded: a word for it, and the sentences of what is
// wrong. Nothing of it is guessed: "No device" is a session that is not connected, a value the device has not is one its
// session misses, another program is the lock beside the file (RecordedTraces). MIT.
import QtQuick
import Telemetry
import "HistoryWords.js" as Words

QtObject {
    id: now
    required property TelemetryHistory history
    required property var traces
    readonly property TelemetryRecorder recorder: history ? history.recorder : null
    readonly property bool hasRun: traces.hasDatabase && traces.runIndex >= 0
    readonly property var newest: hasRun && traces.runs.length > 0 ? traces.runs[0] : null

    // "on", "part": some of the values are recorded, "waits": connected and about to begin, "off": not told to, "away":
    // no device, "none": the device has none of the values, "failed", "other": another program records; "": nothing to say.
    readonly property string kind: !recorder ? (newest && newest.elsewhere === true ? "other" : "")
                                 : !recorder.active ? "off"
                                 : recorder.stoppedUtcMs > 0 || recorder.status === Telemetry.Failed ? "failed"
                                 : recorder.recording ? (missed.length > 0 ? "part" : "on")
                                 : recorder.status === Telemetry.NoSuchPath ? "none"
                                 : recorder.session && recorder.session.connected ? "waits" : "away"
    readonly property bool failed: kind === "failed"

    // Of what the program records, the values the connected device has not.
    readonly property var missed: {
        if (!recorder || !recorder.session || !recorder.session.connected || recorder.status !== Telemetry.NoSuchPath)
            return []
        const lacks = recorder.session.missing || []
        const named = recorder.paths.filter(path => lacks.indexOf(path) >= 0)
        return named.length > 0 ? named : recorder.paths.filter(path => recorder.problem.indexOf(path) >= 0)
    }
    readonly property string file: history ? Words.fileName(history.filePath) : ""
    readonly property string tip: kind === "on" ? qsTr("Recording into %1.").arg(file)
                                : kind === "part" ? qsTr("Recording into %1, but for %2: this device has no such value.").arg(file).arg(Words.names(missed))
                                : kind === "none" ? qsTr("This device has none of the values this program records: %1.").arg(Words.names(recorder.paths))
                                : kind === "waits" ? qsTr("The device is connected. Recording begins in a moment.")
                                : kind === "other" ? qsTr("Another program is recording into this file. The graph grows with it.")
                                : kind === "off" ? qsTr("This program is not recording now. What was recorded is here.")
                                : kind === "away" ? (recorder.session && recorder.session.lookingFor.length > 0
                                    ? qsTr("Looking for %1. Recording goes on when it is back. The time between is a gap.").arg(recorder.session.lookingFor)
                                    : qsTr("Recording goes on when the device is connected. The time between is a gap."))
                                : failed ? stopShort + "." : ""

    // "Not recording since 14:31: the disk is full": since the last reading in the file.
    readonly property string stopShort: !failed ? ""
                                      : recorder.stoppedUtcMs > 0 ? qsTr("Not recording since %1: %2").arg(Words.moment(recorder.stoppedUtcMs)).arg(recorder.stopReason)
                                                                  : qsTr("Not recording: %1").arg(recorder.problem.replace(/[. ]+$/, ""))
    readonly property string stopMore: {
        if (!failed || !(recorder.stoppedUtcMs > 0))
            return ""
        return (hasRun ? qsTr("All before is in the file; what is read meanwhile is lost.") : qsTr("What is read meanwhile is lost."))
               + " " + qsTr("Tried again every 10 s.") + (recorder.stopAdvice.length > 0 ? " " + recorder.stopAdvice : "")
    }
    readonly property string noneWords: kind === "none"
        ? qsTr("Not recording: the device is connected, and has none of the values this program records: %1.").arg(Words.names(recorder.paths)) : ""

    // The last stop of the run that is written, over by now, until somebody has put it away.
    property real put: 0
    readonly property var stop: {
        if (!recorder || !hasRun || failed)
            return null
        const run = traces.runs.find(each => each.runId === recorder.runId)
        const bad = run && run.breaks ? run.breaks.filter(each => each.wrong && each.toUtcMs > put) : []
        return bad.length > 0 ? bad[bad.length - 1] : null
    }
    readonly property string stopWords: stop ? qsTr("Not recorded %1").arg(Words.between(stop.fromUtcMs, stop.toUtcMs)) : ""
    // "room/CO2 is not recorded", until somebody has put it away.
    property string missedPut: ""
    readonly property string missedNames: kind === "part" ? Words.names(missed) : ""
    readonly property bool missedSaid: missedNames.length > 0 && missedNames !== missedPut
    readonly property string missedWords: missed.length === 1 ? qsTr("%1 is not recorded: this device has no such value. The others are.").arg(missedNames)
                                                              : qsTr("%1 are not recorded: this device has no such values. The others are.").arg(missedNames)
    // The panel folded to its name: what is the matter, or which recording it is.
    readonly property string line: {
        if (failed)
            return stopShort
        if (kind === "none")
            return qsTr("Not recording: this device has none of %1").arg(Words.names(recorder.paths))
        if (stop)
            return recorder.recording ? qsTr("Recording. %1").arg(stopWords) : stopWords
        return newest ? Words.span(newest.startUtcMs, newest.endUtcMs, newest.recording || newest.elsewhere === true) : ""
    }
}
