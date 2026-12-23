.pragma library
// One key map for every tree (NT-1, slice 2): the keys the Device tree first
// gave its rows, in one place. The Device tree, Details' trees, the Watchlist's
// Tree and the Viewer's trees hand a key here first and keep only their own -
// Space, editing, picking, finding. MIT.
.import QtQuick as Quick
.import QtQml.Models as Models

// tree: the panel's adapter.
//   rows                          the rows shown
//   current                       the current row, -1 for none
//   setCurrent(row)
//   hasChildren(row), expanded(row), expand(row), collapse(row), parent(row)
//   expandUnder(row), collapseUnder(row)   optional; else the row alone
//   collapseAll()                 optional: every branch folded (the row's menu, RowMenu)
//   activate(row)                 optional: Enter on a row; false lets a branch fold
//   openMenu(row)                 optional: the Menu key, Shift+F10
//   copy(row)                     optional: Ctrl+C; else copyPath
//   copyPath(row)                 optional: Alt+Shift+C (and Ctrl+C without copy)
//   properties(row)               optional: Alt+Enter
// Returns true when the key was the map's, after acting on it.
function handle(event, tree)
{
    const modifiers = event.modifiers & ~Qt.KeypadModifier
    const ctrl = (modifiers & Qt.ControlModifier) !== 0
    const alt = (modifiers & Qt.AltModifier) !== 0
    const shift = (modifiers & Qt.ShiftModifier) !== 0
    const plain = modifiers === 0
    const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
    if (!tree || tree.rows <= 0)
        return false
    const row = tree.current
    // Home and End: the first and the last row (a tree that extends a
    // selection with Shift handles Shift+Home itself, before this map).
    if ((event.key === Qt.Key_Home || event.key === Qt.Key_End) && !ctrl && !alt) {
        tree.setCurrent(event.key === Qt.Key_Home ? 0 : tree.rows - 1)
        return true
    }
    if (row < 0 || row >= tree.rows)
        return false
    if (enter && alt && !ctrl)
        return !!tree.properties && tree.properties(row) !== false
    if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && shift && !ctrl && !alt))
        return !!tree.openMenu && tree.openMenu(row) !== false
    if (event.key === Qt.Key_C && modifiers === Qt.ControlModifier) {
        if (tree.copy)
            return tree.copy(row) !== false
        return !!tree.copyPath && tree.copyPath(row) !== false
    }
    if (event.key === Qt.Key_C && modifiers === (Qt.AltModifier | Qt.ShiftModifier))
        return !!tree.copyPath && tree.copyPath(row) !== false
    const branch = tree.hasChildren(row)
    const open = branch && tree.expanded(row)
    // Right opens a folded branch, and on an open one steps to its first
    // child; Left folds an open branch, else steps to the parent.
    if (event.key === Qt.Key_Right && plain) {
        if (branch && !open)
            tree.expand(row)
        else if (open && row + 1 < tree.rows)
            tree.setCurrent(row + 1)
        return true
    }
    if (event.key === Qt.Key_Left && plain) {
        if (open) {
            tree.collapse(row)
        } else {
            const parent = tree.parent(row)
            if (parent >= 0)
                tree.setCurrent(parent)
        }
        return true
    }
    // "*" opens everything under the row, "-" folds it, keypad or not.
    if ((event.key === Qt.Key_Asterisk || event.text === "*") && !ctrl && !alt) {
        if (tree.expandUnder)
            tree.expandUnder(row)
        else if (branch)
            tree.expand(row)
        return true
    }
    if ((event.key === Qt.Key_Minus || event.text === "-") && !ctrl && !alt) {
        if (tree.collapseUnder)
            tree.collapseUnder(row)
        else if (open)
            tree.collapse(row)
        return true
    }
    // Enter, with Shift or not, acts on the row as the panel says; a branch it
    // leaves folds.
    if (enter && !ctrl && !alt) {
        if (tree.activate && tree.activate(row))
            return true
        if (branch) {
            if (open)
                tree.collapse(row)
            else
                tree.expand(row)
            return true
        }
        return false
    }
    return false
}

// The adapter's parent(row) for a TreeView: the nearest row above it that is
// shallower, -1 at the top - from the view's own depths, whatever its model.
function parentRow(view, row)
{
    if (row <= 0 || row >= view.rows)
        return -1
    const depth = view.depth(row)
    for (let r = row - 1; r >= 0; --r) {
        if (view.depth(r) < depth)
            return r
    }
    return -1
}

// Opens row and every branch under it. The models behind the Viewer's trees
// make a branch's rows when it is opened, which TreeView.expandRecursively()
// does not ask for, so this walks down the rows as they appear. It stops
// opening at `limit` rows: a large file never buries the tree, or the window.
function expandUnder(tree, row, limit)
{
    const model = tree.model
    if (!model || row < 0 || row >= tree.rows)
        return
    const base = tree.depth(row)
    tree.expand(row)
    tree.forceLayout()
    for (let r = row + 1; tree.rows < limit; ++r) {
        if (r >= tree.rows) {
            tree.forceLayout()
            if (r >= tree.rows)
                break
        }
        if (tree.depth(r) <= base)
            break
        if (!tree.isExpanded(r) && model.hasChildren(tree.index(r, 0)))
            tree.expand(r)
    }
    tree.forceLayout()
}

// The adapter of a plain TreeView with a selection model - the Viewer's
// trees; `own` adds or replaces what the panel does itself.
function ofTreeView(tree, own)
{
    return Object.assign({
        rows: tree.rows,
        current: tree.currentRow,
        setCurrent: row => {
            tree.selectionModel.setCurrentIndex(tree.index(row, 0), Models.ItemSelectionModel.NoUpdate)
            tree.positionViewAtRow(row, Quick.TableView.Contain)
        },
        hasChildren: row => tree.model.hasChildren(tree.index(row, 0)),
        expanded: row => tree.isExpanded(row),
        expand: row => tree.expand(row),
        collapse: row => tree.collapse(row),
        parent: row => parentRow(tree, row),
        expandUnder: row => expandUnder(tree, row, 2000),
        collapseUnder: row => tree.collapseRecursively(row),
        collapseAll: () => tree.collapseRecursively()
    }, own)
}
