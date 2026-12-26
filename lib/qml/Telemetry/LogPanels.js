// Which log panels there are, so that Ctrl+F belongs to the only one of a window. MIT.
.pragma library

let all = []

// Each has `seen`, `window` and `alone`, which is said from here.
function look() {
    for (const one of all)
        one.alone = one.seen && all.filter(other => other.seen && other.window === one.window).length === 1
}
function enter(one) {
    all = all.concat([one])
    look()
}
function leave(one) {
    all = all.filter(other => other !== one)
    look()
}
