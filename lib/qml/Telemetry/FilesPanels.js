// The panels of the device's files in a program's windows: which list and which tabs belong together, who of them has the
// list where they stand in one row and it is too narrow for both, and which one asks a question, also before a window
// closes. Each has an object of its own here, whose properties are said from here. And the words the panels share. MIT.
.pragma library

let lists = [], tabs = []
// And what only asks, TelemetryFilesQuestion.
let askers = []
let looking = false, again = false, touches = 0

// What is said changes what is to be seen, and that is looked at again.
function look() {
    again = true
    if (looking)
        return
    looking = true
    try {
        for (let turn = 0; again && turn < 8; ++turn) {
            again = false
            pass()
        }
    } finally {
        looking = false
    }
}
function pass() {
    for (const list of lists) {
        const mine = tabsOf(list.files)
        const beside = mine.find(each => each.row === list.row)
        list.withTabs = !!beside
        list.opened = mine.length > 0
        if (beside && !list.seen)
            list.lend(beside)
    }
    // In between, so that no tabs are without a list for a moment and make one of their own.
    for (const one of tabs)
        one.listSeen = listsOf(one.files).some(each => each.seen)
    for (const list of lists)
        if (list.seen || !list.withTabs)
            list.lend(null)
    const done = []
    for (const one of lists.concat(tabs, askers)) {
        if (!one.files || done.includes(one.files))
            continue
        done.push(one.files)
        const all = lists.concat(tabs, askers).filter(each => each.files === one.files), who = asker(all)
        // The new one first: in between nobody would be there to ask.
        if (who)
            who.asks = true
        for (const each of all)
            each.asks = each === who
    }
}
// Who asks: in the window that had the keys last, for there it was pressed; a panel that is to be seen before one on another
// page. While it is asked it stays there, wherever the person goes. Nobody, where all their windows are closed, or where none of them takes a question of this
// kind: the files say that then.
function asker(all) {
    const kind = all[0]?.files.question.what
    const open = all.filter(each => each.there && each.mayAsk && (!kind || !each.kinds || each.kinds.includes(kind))), up = open.filter(each => !each.minimal)
    // A minimised window only where there is no other: nobody would see it.
    const there = up.length > 0 ? up : open, now = there.find(each => each.asks)
    if (now && now.files.question.number !== undefined)
        return now
    return there.reduce((best, each) => !best || each.touched > best.touched || (each.touched === best.touched && each.seen && !best.seen) ? each : best, null)
}
// What asks before a window closes, one for the files of a session: made with the first panel that shows them, and there as long as they are. The panel may be
// gone by then, or show another session's.
let guards = []
function guardOf(files) {
    guards = guards.filter(each => !!each?.files)
    const there = guards.find(each => each.files === files)
    if (there || !files)
        return there ?? null
    const made = Qt.createComponent("FilesLeaving.qml"), one = made.status === 1 ? made.createObject(files, { files: files }) : null // Component.Ready
    if (!one)
        console.warn(made.errorString())
    else
        guards = guards.concat([one])
    return one
}
// Not where the program asks by itself: every panel that shows them now says so.
function mayAsk(files) {
    const all = listsOf(files).concat(tabsOf(files))
    return all.length === 0 || all.some(each => each.mayAsk)
}
// Edits are to be seen in it, and nowhere once it is closed.
function lastSeen(files, window) {
    const all = tabsOf(files).filter(each => each.there)
    return all.length > 0 && all.every(each => each.window === window)
}
// Whose writes may be cut, for a person said so of this closing: others may have a question yet, and are asked after it.
let over = [], leaving = null
function asksToLeave(one) { leaving = one }
function mayCut(files) { over = over.concat([files]) }
function cuts(files) { return over.includes(files) }
// It stays open after all, or has closed: the next time everything is asked again.
function settled(one) {
    if (leaving === null || leaving === one) {
        leaving = null
        over = []
    }
}
function answered(one) {
    if (leaving === one)
        leaving = null
}

// This window has the keys now.
function touch(window) {
    ++touches
    for (const one of lists.concat(tabs, askers))
        if (one.window === window)
            one.touched = touches
    look()
}
function enterList(one) {
    lists = lists.concat([one])
    enter(one)
}
function enterTabs(one) {
    tabs = tabs.concat([one])
    enter(one)
}
// No guard with it: before a window closes the panels ask.
function enterAsker(one) {
    askers = askers.concat([one])
    join(one)
}
function enter(one) {
    if (one.mayAsk)
        guardOf(one.files)
    join(one)
}
function join(one) {
    if (one.active)
        touch(one.window)
    else
        look()
}
function leave(one) {
    // A list goes back from the tabs that have it, before it is no more.
    if (one.lentTo)
        one.lend(null)
    for (const list of lists)
        if (list.lentTo === one)
            list.lend(null)
    lists = lists.filter(other => other !== one)
    tabs = tabs.filter(other => other !== one)
    askers = askers.filter(other => other !== one)
    look()
}
function listsOf(files) { return files ? lists.filter(each => each.files === files) : [] }
function tabsOf(files) { return files ? tabs.filter(each => each.files === files) : [] }
// The one of these that F6 leads to: in the same window before another one, and only where it is to be seen.
function near(all, one) {
    const seen = all.filter(each => each.seen)
    return seen.find(each => each.window === one.window) ?? seen[0] ?? null
}
function go(to, from) {
    if (to.window !== from.window)
        to.window.requestActivate()
    to.enter()
}

// Nobody in this window has the keys: a dialog or a menu had them, and gave them back to no one.
function keysFree(panel, now) {
    for (let each = panel.parent; now && each; each = each.parent)
        if (each === now)
            return true
    return !now
}

// "%1: %2 on the device" with all of them at once: a value may have a "%2" of its own.
function fill(words, ...values) { return words.replace(/%L?([1-9])/g, (all, at) => values[at - 1] ?? all) }
// What is another in the copy, by its values: "limit: 21.5 on the device, 23 in your copy, and 2 more are different". "" where that is not known. `kept`: than in
// an earlier file, which is not what the device has.
function differs(it, kept) {
    if (!it || it.what === undefined)
        return ""
    const first = fill(it.device === undefined ? qsTr("%1: only in your copy") : it.yours === undefined ? (kept ? qsTr("%1: only in this one") : qsTr("%1: only on the device"))
                       : kept ? qsTr("%1: %2 in this one, %3 in your copy") : qsTr("%1: %2 on the device, %3 in your copy"), it.what, it.device, it.yours)
    return it.more === 0 ? first : it.more === 1 ? fill(qsTr("%1, and 1 more is different"), first)
                                 : fill(qsTr("%1, and %2 more are different"), first, Number(it.more).toLocaleString(Qt.locale(), "f", 0))
}
function nameOf(path) { return path.substring(path.lastIndexOf("/") + 1) }
// The same to the second, for two writes may lie close together.
function exactTime(when) {
    if (!when || isNaN(when.getTime()))
        return ""
    const time = when.toLocaleTimeString(Qt.locale(), Qt.locale().timeFormat(0).replace(/ *t+/g, "")) // Locale.LongFormat, without the zone
    return when.toDateString() === new Date().toDateString() ? time : when.toLocaleDateString(Qt.locale(), 1) + " " + time // Locale.ShortFormat
}
// These names, and of two that are one the nearest folder of their places that is not the other's too: "plan.csv (Store [S-0002])".
function namesOf(names, places) {
    return names.map((name, one) => {
        const other = names.findIndex((each, at) => at !== one && each === name)
        if (other < 0)
            return name
        const mine = places[one].split("/").reverse(), theirs = places[other].split("/").reverse()
        const folder = mine.find((part, at) => at > 0 && part !== theirs[at])
        return folder === undefined ? name : qsTr("%1 (%2)").arg(name).arg(folder)
    })
}
// "14:20", with the date when it is not today's, in the computer's own form.
function timeText(when) {
    if (!when || isNaN(when.getTime()))
        return ""
    const short_ = 1 // Locale.ShortFormat
    return when.toDateString() === new Date().toDateString() ? when.toLocaleTimeString(Qt.locale(), short_) : when.toLocaleString(Qt.locale(), short_)
}
