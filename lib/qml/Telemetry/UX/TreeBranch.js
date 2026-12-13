.pragma library
// The current branch of a TreeView (NT-1, the kinds design, E): the current
// row if it is an open branch, else its parent, and the rows below it at that
// level - the rows whose guide at that level is drawn brighter. The tree says
// which rows have children and which row is a row's parent; the Device tree
// and Details' trees use it, the Watchlist its model's branchSpan(). MIT.

// {level, from, to}, or null when no branch has rows below it (no current
// row, a top-level leaf, a branch folded or empty).
function span(view, row, hasChildren, parentRow)
{
    if (!view || row < 0 || row >= view.rows)
        return null
    let branch = row
    if (!(hasChildren(row) && view.isExpanded(row))) {
        if (view.depth(row) === 0)
            return null
        branch = parentRow(row)
        if (branch < 0)
            return null
    }
    const level = view.depth(branch)
    let last = branch
    for (let r = branch + 1; r < view.rows && view.depth(r) > level; ++r)
        last = r
    return last > branch ? {level: level, from: branch + 1, to: last} : null
}
