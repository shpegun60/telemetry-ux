// The panels of the device's files in a program's windows: which list and which tabs belong together, who of them has the
// list where they stand in one row and it is too narrow for both, and which one asks a question. Each has an object of its
// own here, whose properties are said from here. And the words the panels share. MIT.
.pragma library

let lists = [], tabs = []
let looking = false, again = false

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
    for (const one of lists.concat(tabs)) {
        const all = listsOf(one.files).concat(tabsOf(one.files))
        one.asks = one === (all.find(each => each.seen) || all[0])
    }
}
function enterList(one) {
    lists = lists.concat([one])
    look()
}
function enterTabs(one) {
    tabs = tabs.concat([one])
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
    look()
}
function listsOf(files) { return files ? lists.filter(each => each.files === files) : [] }
function tabsOf(files) { return files ? tabs.filter(each => each.files === files) : [] }

// Nobody in this window has the keys: a dialog or a menu had them, and gave them back to no one.
function keysFree(panel, now) {
    for (let each = panel.parent; now && each; each = each.parent)
        if (each === now)
            return true
    return !now
}

function nameOf(path) { return path.substring(path.lastIndexOf("/") + 1) }
// "14:20", with the date when it is not today's, in the computer's own form.
function timeText(when) {
    if (!when || isNaN(when.getTime()))
        return ""
    const short_ = 1 // Locale.ShortFormat
    return when.toDateString() === new Date().toDateString() ? when.toLocaleTimeString(Qt.locale(), short_) : when.toLocaleString(Qt.locale(), short_)
}
