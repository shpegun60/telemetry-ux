// DT-1: one grid row of a value table - up to eight consecutive elements of
// an array of scalars side by side, as many to a line as keep every number
// whole (eight, else four, two or one), each a cell that opens its own
// editor where the value takes text. The cells are the model's GridCellsRole;
// one editor at a time opens over the cell being edited. In offsets mode the
// same layout shows "+0 … +7" over the cells instead: the header an open
// array's own row carries, so a cell's index is read, never counted. What
// the open cell has to say, and why one was left as it was, is one line under
// them all: a cell is too narrow for words. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry.UX

Item {
    id: grid
    // One map per element, as its own row would answer (ValueModel's
    // GridCellsRole): name, value, editorText, editable, unsent, beyond, ...
    property var cells: []
    // The header of an open array: offsets only, laid out as its grid rows.
    property bool offsets: false
    property int offsetCount: 8
    // The current cell, the row being current while its table has the keys.
    property int column: -1
    property bool active: false
    property bool highlighted: false
    // Changes off or the owner busy: the values show, nothing opens.
    property bool locked: false
    // The values are from before something changed the device: muted, italic.
    property bool stale: false
    // function(element): the characters a value of its type may take.
    property var roomChars: function(element) { return 1 }
    // The elements' one unit, once after the last cell, in a slot as wide as
    // the table's widest unit so the cells line up with the values above.
    property string unit: ""
    property real unitWidth: 0
    // Where the row's index stands, from this item's left (negative: in the
    // name column), for the index of each line after the first.
    property real indexX: 0
    // function(index, text): the value's text into the element; true when it
    // is a value. function(index, text): the device's refusal, or "".
    // function(index, text, direction): the text moved by the device's step.
    // back: the value from before, as ValueCell.setText has it.
    property var setText: null
    property var limitsCheck: null
    property var stepText: null
    property bool reducedMotion: false
    // "[3] not changed: ...", held by the owner, whose rows are reused: refused()
    // gives it the words, and "" when a cell is opened anew.
    property string refusal: ""
    signal refused(string words)
    // The line's room, from indexX.
    property real captionWidth: Math.max(0, width - indexX)
    // A cell was tapped (made current); Tab left a cell's editor; an editor closed.
    signal picked(int index)
    signal tabbed(int index, bool forward)
    signal finished(bool byKey)
    signal measured(real width)

    // The body's size in the values' own face, as every value is drawn.
    property font font: Qt.application.font
    readonly property font numberFont: font.pixelSize > 0 ? Qt.font({ family: Type.fixedFamily, pixelSize: font.pixelSize })
                                                          : Qt.font({ family: Type.fixedFamily, pointSize: font.pointSize })
    readonly property font staleFont: Qt.font(numberFont.pixelSize > 0
        ? { family: Type.fixedFamily, pixelSize: numberFont.pixelSize, italic: true }
        : { family: Type.fixedFamily, pointSize: numberFont.pointSize, italic: true })
    FontMetrics { id: numbers; font: grid.numberFont }

    // An element as it is drawn: with as many digits after the point as the device says.
    function drawn(element) {
        return typeof element.rounded === "string" && element.rounded.length > 0 ? element.rounded
             : String(element.value === undefined ? "" : element.value)
    }
    readonly property int count: offsets ? offsetCount : (cells ? cells.length : 0)
    // The gutter of a table's columns: two long numbers never read as one.
    readonly property real gap: Type.columnGap
    // The widest number of this row, whole, with the editor's padding on
    // both sides; the table's widest when its owner shares it, so every grid
    // row of a table lays out alike. A cell not read yet counts what its type
    // may need, so a table keeps its lines and cells per line when its
    // values come; a value wider still lays the table out again, once.
    readonly property real ownWidest: {
        let most = numbers.advanceWidth("+7")
        if (!offsets)
            for (let i = 0; i < count; ++i)
                most = Math.max(most, numbers.advanceWidth(cells[i].value === "–"
                    ? "0".repeat(roomChars(cells[i])) : drawn(cells[i])))
        return Math.ceil(most) + 2 * Type.tight
    }
    property real sharedWidest: 0
    readonly property real widest: Math.max(ownWidest, sharedWidest)
    readonly property real unitSlot: unit.length > 0 ? Math.max(unitWidth, unitMetrics.advanceWidth) + Type.groupSpacing : 0
    TextMetrics { id: unitMetrics; font: grid.numberFont; text: grid.unit }
    // The room one cell and the unit need: what the owner may give from the
    // name's spare room when a single number is wider than the value's.
    readonly property real needed: widest + unitSlot
    onOwnWidestChanged: if (!offsets) measured(ownWidest)
    Component.onCompleted: if (!offsets) measured(ownWidest)

    readonly property real room: Math.max(0, width - unitSlot)
    readonly property int perLine: {
        for (const n of [8, 4, 2]) {
            if (n * widest + (n - 1) * gap <= room)
                return n
        }
        return 1
    }
    readonly property int lines: offsets ? 1 : (count > 0 ? Math.ceil(count / perLine) : 1)
    // A cell is as wide as eight to a line would make it, never narrower than
    // its number: fewer to a line keep that width, the first columns of the
    // eight, beside the row's index rather than across the table from it.
    readonly property real cellWidth: Math.max(widest, (room - 7 * gap) / 8)
    readonly property real blockX: 0
    implicitHeight: lines * Type.rowHeight
        + (caption.text.length > 0 ? Type.tight + Math.ceil(caption.contentHeight) + Type.spacing : 0)
    // The first element's index, from its name: "[16]" is 16.
    readonly property int firstIndex: count > 0 && !offsets ? parseInt(String(cells[0].name).replace(/[^0-9]/g, "")) : 0

    function cellX(index) { return blockX + (index % perLine) * (cellWidth + gap) }
    function cellY(index) { return Math.floor(index / perLine) * Type.rowHeight }
    function canOpen(index) {
        return !offsets && index >= 0 && index < count && cells[index].editable === true && !locked
            && typeof setText === "function"
    }
    // Opens the cell's editor; false when it takes no text now. The one editor
    // is closed on its own cell first, which then says why its text was refused.
    function begin(index) {
        if (!canOpen(index))
            return false
        if (!passing)
            refused("")
        leave()
        editing = index
        return editor.item ? editor.item.begin() : false
    }
    // Closes the open cell as leaving it does.
    function leave() {
        if (editorOpen)
            editor.item.keep(false, true)
    }
    // The row is another one's now.
    function reset() {
        if (editor.item)
            editor.item.reset()
    }
    // Tab goes on from a cell just refused: its words stay.
    property bool passing: false
    readonly property bool editorOpen: editing >= 0 && !!editor.item && editor.item.open === true
    // The cell being edited, for a panel that asks what it holds.
    readonly property Item openCell: editorOpen ? editor.item : null
    property int editing: -1

    // The header: the offsets of one line, muted, each over its cells' column.
    Repeater {
        model: grid.offsets ? Math.min(grid.perLine, grid.count) : 0
        delegate: Label {
            required property int index
            objectName: "gridOffset"
            x: grid.cellX(index)
            width: grid.cellWidth
            height: Type.rowHeight
            rightPadding: Type.tight
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            font: grid.numberFont
            text: "+" + index
            color: grid.highlighted ? Theme.selectedForeground : Theme.textMuted
            Accessible.ignored: true
        }
    }
    // Each line after the first says its own first index, in the name column.
    Repeater {
        model: grid.offsets ? 0 : Math.max(0, grid.lines - 1)
        delegate: Label {
            required property int index
            objectName: "gridLineIndex"
            x: grid.indexX
            y: (index + 1) * Type.rowHeight
            height: Type.rowHeight
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            font: grid.font
            text: "[" + (grid.firstIndex + (index + 1) * grid.perLine) + "]"
            color: grid.highlighted ? Theme.selectedForeground : Theme.textSecondary
            Accessible.ignored: true
        }
    }
    Repeater {
        model: grid.offsets ? 0 : grid.count
        delegate: Item {
            id: cell
            required property int index
            readonly property var element: grid.cells[index] !== undefined ? grid.cells[index] : ({})
            readonly property bool beyond: typeof element.beyond === "number" && element.beyond !== 0
            readonly property bool current: grid.active && grid.column === index
            // No value yet: not read, not called.
            readonly property bool noValue: element.value === "\u2013"
            // An edit still waiting is what was typed, not an old value.
            readonly property bool stale: element.stale !== undefined ? element.stale === true : grid.stale
            objectName: "gridCell"
            x: grid.cellX(index)
            y: grid.cellY(index)
            width: grid.cellWidth
            height: Type.rowHeight
            visible: grid.editing !== index || !grid.editorOpen
            Accessible.role: Accessible.Cell
            Accessible.name: {
                const shown = !noValue ? grid.drawn(element)
                    : grid.unit.length > 0 ? qsTr("not read, unit %1").arg(grid.unit) : qsTr("not read")
                const spoken = grid.unit.length > 0 && shown.length > 0 && !noValue
                    ? qsTr("%1 %2").arg(shown).arg(grid.unit) : shown
                return qsTr("%1, %2").arg(element.name || "").arg(spoken)
            }
            Accessible.description: [beyond ? element.beyondWords : "", element.unsent === true ? qsTr("edited, not applied") : "",
                element.limitsHint || "", element.note || ""].filter(function(part) { return part.length > 0 }).join("\n")
            // A cell takes a click: it shows where the pointer is.
            Rectangle {
                objectName: "gridCellHover"
                anchors.fill: parent
                radius: Type.radius
                color: Theme.stateHover
                visible: cellHover.hovered && !cell.current && !grid.highlighted
                Accessible.ignored: true
            }
            Label {
                objectName: "gridCellValue"
                anchors.fill: parent
                rightPadding: Type.tight
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                font: cell.stale && !cell.noValue ? grid.staleFont : grid.numberFont
                text: grid.drawn(cell.element)
                // A reading past the device's range in the warning colour,
                // with its corner mark and its words in the tooltip (VL-3).
                color: cell.beyond ? Theme.warning
                    : grid.highlighted ? Theme.selectedForeground
                    : cell.stale || cell.noValue ? Theme.textMuted : Theme.textPrimary
            }
            // Past the device's range: a corner, never colour alone.
            Item {
                objectName: "gridCellBeyond"
                visible: cell.beyond
                anchors.top: parent.top
                anchors.right: parent.right
                width: Math.round(Type.bodyPixels * 0.45)
                height: width
                clip: true
                Accessible.ignored: true
                Rectangle {
                    width: parent.width * 1.42
                    height: width
                    rotation: 45
                    x: parent.width - width / 2
                    y: -height / 2
                    color: Theme.warning
                }
            }
            // Edited, not applied: the accent under the number, as the row's
            // mark at its left says the row holds one.
            Rectangle {
                objectName: "gridCellUnsent"
                visible: cell.element.unsent === true
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: parent.width - Type.tight
                height: 2
                color: Theme.accent
                Accessible.ignored: true
            }
            Rectangle {
                objectName: "gridCellFocus"
                anchors.fill: parent
                color: "transparent"
                border.width: 2
                border.color: Theme.focusRing
                radius: Type.radius
                visible: cell.current && !grid.editorOpen
                Accessible.ignored: true
            }
            HoverHandler { id: cellHover }
            PlainToolTip {
                delay: 700
                visible: cellHover.hovered
                text: {
                    const shown = String(cell.element.value === undefined ? "" : cell.element.value)
                    const head = grid.unit.length > 0 && shown.length > 0 && shown !== "–"
                        ? qsTr("%1 = %2 %3").arg(cell.element.name || "").arg(shown).arg(grid.unit)
                        : qsTr("%1 = %2").arg(cell.element.name || "").arg(shown)
                    return [head, cell.beyond ? cell.element.beyondWords : "", cell.element.limitsHint || "",
                            cell.element.note || ""].filter(function(part) { return part.length > 0 }).join("\n")
                }
            }
            TapHandler {
                onTapped: {
                    grid.picked(cell.index)
                    grid.begin(cell.index)
                }
            }
        }
    }
    // The elements' unit, once, after the last cell of the first line.
    Label {
        objectName: "gridUnit"
        visible: grid.unit.length > 0 && !grid.offsets
        x: grid.room + Type.groupSpacing
        height: Type.rowHeight
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        font: grid.numberFont
        text: grid.unit
        color: grid.highlighted ? Theme.selectedForeground : Theme.textSecondary
        Accessible.ignored: true
    }
    // The one editor: made when a cell of the row is first edited, then kept
    // for the row's life and shown over the cell being edited while it is
    // open - never destroyed from its own signal, never made for rows only
    // looked at.
    Loader {
        id: editor
        active: !grid.offsets && grid.editing >= 0
        visible: grid.editorOpen
        x: grid.editing >= 0 ? grid.cellX(grid.editing) : 0
        y: grid.editing >= 0 ? grid.cellY(grid.editing) : 0
        width: grid.cellWidth
        z: 2
        sourceComponent: ValueCell {
            objectName: "gridCellEditor"
            readonly property var element: grid.editing >= 0 && grid.cells[grid.editing] !== undefined ? grid.cells[grid.editing] : ({})
            name: element.name || ""
            value: String(element.value === undefined ? "" : element.value)
            typeText: element.typeText || ""
            editable: element.editable === true
            editorText: String(element.editorText === undefined ? "" : element.editorText)
            deviceText: String(element.deviceText === undefined ? "" : element.deviceText)
            editorKind: element.editorKind || "text"
            editorChoices: element.editorChoices !== undefined ? element.editorChoices : []
            defaultText: element.defaultText || ""
            canonicalText: String(element.canonicalText === undefined ? "" : element.canonicalText)
            takes: element.takes || ""
            limitsHint: element.limitsHint || ""
            // Its line is the grid's own.
            captionRoom: -1
            beyond: typeof element.beyond === "number" ? element.beyond : 0
            beyondWords: element.beyondWords || ""
            // The cell's editor may grow over the cells before it in its line.
            editorRoom: grid.editing >= 0 ? grid.cellX(grid.editing) : 0
            highlighted: grid.highlighted
            locked: grid.locked
            reducedMotion: grid.reducedMotion
            // For the panel that asks what it holds.
            readonly property string path: element.path || ""
            setText: function(text, back) { return typeof grid.setText === "function" && grid.setText(grid.editing, text, back === true) }
            limitsCheck: function(text) { return typeof grid.limitsCheck === "function" ? grid.limitsCheck(grid.editing, text) : "" }
            stepText: function(text, direction) {
                return typeof grid.stepText === "function" ? grid.stepText(grid.editing, text, direction) : ""
            }
            onTabbed: function(forward) {
                grid.passing = refusal.length > 0
                grid.tabbed(grid.editing, forward)
                grid.passing = false
            }
            onFinished: function(byKey) {
                if (refusal.length > 0)
                    grid.refused(qsTr("%1 not changed: “%2” · %3").arg(name).arg(takenFrom).arg(whyInvalid()))
                grid.finished(byKey)
            }
        }
    }
    // The line, in the words of a single value's line 2.
    Label {
        id: caption
        objectName: "gridCaption"
        readonly property Item cell: grid.openCell
        readonly property bool wrong: cell !== null && cell.invalid
        readonly property bool encoded: cell !== null && cell.floating && cell.canonicalText.length > 0
            && cell.currentText().length > 0 && cell.currentText() !== cell.canonicalText
        visible: text.length > 0
        x: grid.indexX
        y: grid.lines * Type.rowHeight + Type.tight
        width: grid.captionWidth
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
        font.pointSize: Type.caption
        text: wrong ? cell.whyInvalid()
            : grid.refusal.length > 0 ? grid.refusal
            : cell === null ? ""
            : [cell.besideWords, cell.limitsHint, encoded ? qsTr("Encoded: %1 (%2)").arg(cell.canonicalText).arg(cell.typeText) : ""]
                .filter(function(part) { return part.length > 0 }).join(" · ")
        color: wrong || grid.refusal.length > 0 ? Theme.error : grid.highlighted ? Theme.selectedForeground : Theme.textSecondary
        HoverHandler { id: captionHover }
        PlainToolTip {
            delay: 700
            visible: captionHover.hovered && caption.truncated
            text: caption.text
        }
    }
}
