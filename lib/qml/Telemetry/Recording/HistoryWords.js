// The words of the panel of what was recorded: times that say their day, sizes, names in a sentence. MIT.
.pragma library

function sameDay(a, b) { return new Date(a).toDateString() === new Date(b).toDateString() }

// "19 Dec", with the year where it is another.
function dayName(ms) {
    const at = new Date(ms)
    return at.toLocaleDateString(Qt.locale(), at.getFullYear() === new Date().getFullYear() ? "d MMM" : "d MMM yyyy")
}

// "today", "yesterday", "19 Dec".
function day(ms) {
    const at = new Date(ms), now = new Date()
    const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(at.getFullYear(), at.getMonth(), at.getDate())) / 86400000)
    return days === 0 ? qsTr("today") : days === 1 ? qsTr("yesterday") : dayName(ms)
}

// "14:31" of today, "25 Dec 14:31" of another day.
function moment(ms, form) {
    return (sameDay(ms, Date.now()) ? "" : dayName(ms) + " ") + Qt.formatTime(new Date(ms), form || "HH:mm")
}

// "from 14:31 to 14:52", with the seconds where a minute would say nothing.
function between(from, to) {
    const form = to - from < 120000 ? "HH:mm:ss" : "HH:mm"
    return qsTr("from %1 to %2").arg(moment(from, form)).arg(sameDay(from, to) ? Qt.formatTime(new Date(to), form) : moment(to, form))
}

// "today 14:02 to now", "yesterday 07:05 to 22:40", "16 Dec 08:00 to 23 Dec 08:00".
function span(from, to, on) {
    const form = to - from < 300000 ? "HH:mm:ss" : "HH:mm"
    const start = day(from) + " " + Qt.formatTime(new Date(from), form)
    return on ? qsTr("%1 to now").arg(start)
              : qsTr("%1 to %2").arg(start).arg((sameDay(from, to) ? "" : day(to) + " ") + Qt.formatTime(new Date(to), form))
}

function raised(words) { return words.charAt(0).toUpperCase() + words.substring(1) }
function count(number) { return Number(number).toLocaleString(Qt.locale(), "f", 0) }
function size(bytes) { return Qt.locale().formattedDataSize(bytes, bytes < 10485760 ? 1 : 0) }
// A path as the desktop writes it.
function desktopPath(path) { return Qt.platform.os === "windows" ? String(path).replace(/\//g, "\\") : String(path) }
// The folder a file is in, as a URL.
function folderUrl(path) { return fileUrl(String(path).replace(/[\\/][^\\/]*$/, "")) }
function fileUrl(path) {
    const parts = String(path).replace(/\\/g, "/").split("/")
    return (parts[0].length > 0 ? "file:///" : "file://")
           + parts.map((part, at) => at === 0 && /^[A-Za-z]:$/.test(part) ? part : encodeURIComponent(part)).join("/")
}
function fileName(path) { return String(path).replace(/^.*[\\/]/, "") }

// Three of them at the most, "A, B, C and 5 more".
function names(list) {
    if (list.length < 2)
        return list.length === 1 ? list[0] : ""
    return list.length <= 3 ? qsTr("%1 and %2").arg(list.slice(0, -1).join(", ")).arg(list[list.length - 1])
                            : qsTr("%1 and %2 more").arg(list.slice(0, 3).join(", ")).arg(list.length - 3)
}

// "15 MiB for 21 h of recording. A day adds about 17 MiB.": the pace is the file's own, and is said from an hour on.
// Of a run in sessions each has the run's times.
function pace(bytes, runs) {
    const seen = {}
    let hours = 0
    for (const run of runs) {
        if (seen[run.runId])
            continue
        seen[run.runId] = true
        let ms = run.endUtcMs - run.startUtcMs
        for (const gap of run.breaks || [])
            ms -= gap.toUtcMs - gap.fromUtcMs
        hours += ms / 3600000
    }
    if (hours < 1)
        return size(bytes)
    return qsTr("%1 for %2 of recording. A day adds about %3.").arg(size(bytes))
           .arg(hours < 48 ? qsTr("%1 h").arg(Math.round(hours)) : qsTr("%1 days").arg(Math.round(hours / 24))).arg(size(bytes / hours * 24))
}
