// The drag badge images rotate through eight file names, with a token of its own per process, one rotation for the
// whole process (a library: shared by every DragBadge). MIT.
.pragma library

// Made once per process: two programs side by side never write each
// other's files.
var token = Date.now().toString(36) + Math.random().toString(36).slice(2, 8)
var slot = 0

function next() {
    slot = (slot + 1) % 8
    return token + "-" + slot
}
