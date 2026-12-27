// The rows of a list that is open while what it lists changes under it. A recording's
// runs are another array every three seconds while one is written, and a view over an
// array begins anew each time: its mark went to the first row, its place to the top,
// and Enter or a click took another row than the one it was meant for. Here a row is
// one row for as long as its key is there. Its words change in place; others come and
// go around it, and the view stays where it is. MIT.
import QtQuick

QtObject {
    id: rows
    // What there is now: an array of objects with a key each, no two alike, and the words
    // named here, texts and booleans.
    property var entries: []
    property var words: []
    // The view over them: what is at its top stays there as rows come above it.
    property ListView view: null
    // Whether they are looked at: a list that is closed is not kept up to date.
    property bool active: true
    onActiveChanged: if (active) follow()
    onEntriesChanged: follow()
    readonly property ListModel model: ListModel {}

    // The row of a key; -1 without one.
    function rowOf(key) { return shown.findIndex(function(row) { return row.key === key }) }
    function keyAt(row) { return row >= 0 && row < shown.length ? shown[row].key : "" }
    // Other rows altogether, another filter say: the view begins at the first of them.
    function begin() {
        shown = []
        model.clear()
        follow()
        if (view)
            view.positionViewAtBeginning()
    }
    // The marked row where it can be seen: a list that is opened again stands where it was left.
    function show() {
        if (view && view.currentIndex >= 0)
            view.positionViewAtIndex(view.currentIndex, ListView.Contain)
    }

    // The rows as the model has them, to compare without asking it.
    property var shown: []
    function follow() {
        if (!active)
            return
        const next = entries.map(function(entry) {
            const row = { key: entry.key }
            for (const word of words)
                row[word] = entry[word]
            return row
        })
        const top = view && view.visible ? view.indexAt(1, view.contentY + 1) : -1
        const held = top >= 0 ? view.itemAtIndex(top) : null
        const heldKey = held ? keyAt(top) : "", below = held ? view.contentY - held.y : 0
        const now = shown
        const wanted = new Set(next.map(function(row) { return row.key }))
        for (let i = now.length - 1; i >= 0; --i)
            if (!wanted.has(now[i].key)) {
                model.remove(i)
                now.splice(i, 1)
            }
        if (now.length === 0) {
            if (next.length > 0)
                model.append(next)
            shown = next
            return
        }
        let moved = false
        for (let i = 0; i < next.length; ++i) {
            const row = next[i]
            if (i >= now.length || now[i].key !== row.key) {
                const from = now.findIndex(function(other, at) { return at > i && other.key === row.key })
                moved = true
                if (from < 0) {
                    model.insert(i, row)
                    now.splice(i, 0, row)
                    continue
                }
                model.move(from, i, 1)
                now.splice(i, 0, now.splice(from, 1)[0])
            }
            if (words.some(function(word) { return now[i][word] !== row[word] })) {
                model.set(i, row)
                now[i] = row
            }
        }
        if (!moved || heldKey.length === 0 || view.moving)
            return
        view.forceLayout()
        const again = view.itemAtIndex(rowOf(heldKey))
        if (again)
            view.contentY = Math.min(again.y + below, Math.max(view.originY, view.originY + view.contentHeight - view.height))
    }
    Component.onCompleted: follow()
}
