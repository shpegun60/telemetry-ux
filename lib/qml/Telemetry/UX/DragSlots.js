// The drag badge images rotate through eight file names, one rotation for the
// whole process (a library: shared by every DragBadge). MIT.
.pragma library

var slot = 0

function next() {
    slot = (slot + 1) % 8
    return slot
}
