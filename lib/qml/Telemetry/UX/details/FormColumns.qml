// Where the columns of a table without arrays stand (DE-3): Name to 14 em or
// its longest name, Value and Range at their own widths, and the last text
// column takes the rest. Also whether the endpoint's facts fit beside such a
// table. Both are counted from the endpoint's types (selectionInfo's widest*
// texts), so a read, an edit, a fold or a dragged line never moves the facts,
// and beside them nothing in the table is cut. No drawing of its own. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: columns
    visible: false

    // The table is laid out from the left (no array in the endpoint).
    property bool active: false
    // selectionInfo as the provider gave it; {} from one that says no widths.
    property var texts: ({})
    property font nameFont
    property var order: ["value", "range", "type"]
    // The user's widths, in ems: {name, value, range, type}; -1 automatic.
    property var stored: ({})
    property string typeVisibility: "auto"
    property string rangeVisibility: "auto"
    // While a line is dragged: no column comes or goes.
    property var typeHeld: null
    property var rangeHeld: null
    property bool rangeDeclared: false
    property real rangeNeed: 0
    // What the rows measured so far.
    property real valueSeen: 0
    property real numberSeen: 0
    property real typeSeen: 0
    property real typeShortSeen: 0
    property real namesSeen: 0
    property real unitSeen: 0
    // The pane, its content's width, and the scroll bar it may show.
    property real paneWidth: 0
    property real bodyWidth: 0
    property real barWidth: 0

    // ---- What the types say ----
    readonly property bool known: active && texts.widestNames !== undefined && typeof texts.widestValue === "string"
                                  && typeof texts.widestType === "string"
    readonly property real textStart: Type.padding + Type.indent + Type.iconSize + Type.spacing
    // The right end of the longest name at whole indents.
    readonly property real nameWhole: {
        void nameMetrics.height
        if (!known)
            return 0
        let widest = 0
        for (let depth = 0; depth < texts.widestNames.length; ++depth)
            for (const name of texts.widestNames[depth])
                widest = Math.max(widest, depth * Type.indent + nameMetrics.advanceWidth(name))
        return textStart + Math.ceil(widest) + 1
    }
    readonly property real unitSlot: {
        const widest = !known ? unitSeen : texts.widestUnit ? Math.ceil(unitText.implicitWidth) : 0
        return widest > 0 ? widest + Type.groupSpacing : 0
    }
    readonly property real unitWidth: Math.max(0, unitSlot - Type.groupSpacing)
    // Any value the types can hold, which is what the column takes: neither a
    // read nor another name picked for an enum moves a column. And the widest
    // one shown so far, all it keeps where the others have no room for more.
    readonly property real valueWhole: known ? Math.max(valueLeast, Math.ceil(wholeText.implicitWidth) + unitSlot) : 0
    readonly property real valueUsual: Math.max(valueLeast, valueSeen)
    readonly property real valueLeast: Math.ceil(Type.bodyPixels * 4.2)
    readonly property real typeWhole: Math.max(Type.bodyPixels * 3, typeSeen, known ? Math.ceil(typeText.implicitWidth) : 0)
    readonly property real nameNeed: Math.max(nameWhole, namesSeen)

    // ---- Beside the table or above it ----
    readonly property real factsWidth: Math.round(Type.bodyPixels * 16.5)
    readonly property real factsGap: Type.columnGap + Type.padding
    readonly property real factsRoom: factsGap + factsWidth + Type.padding
    readonly property bool wide: paneWidth >= Type.bodyPixels * 52
    // The bar's room is kept free, so a table that grows past the pane and
    // brings the bar does not send the facts above.
    readonly property bool beside: known && wide
        && nameWhole + Type.columnGap + valueWhole
           + (rangeDeclared && rangeVisibility !== "hidden" ? Type.columnGap + rangeNeed : 0)
           + (typeVisibility !== "hidden" ? Type.columnGap + Math.max(Type.bodyPixels * 3, Math.ceil(typeText.implicitWidth)) : 0)
           + Type.padding <= paneWidth - barWidth - factsRoom
    readonly property real tableWidth: Math.max(0, bodyWidth - (beside ? factsRoom : 0))

    FontMetrics { id: nameMetrics; font: columns.nameFont }
    // The widest texts as their cells draw them: in the cell's own font, and
    // with the pixel a "V" is painted past its advance, or it is cut.
    Text { id: unitText; font.family: Type.fixedFamily; text: columns.texts.widestUnit || "" }
    Label { id: wholeText; font.family: Type.fixedFamily; text: columns.texts.widestValue || "" }
    Label { id: typeText; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: columns.texts.widestType || "" }

    // ---- The columns ----
    readonly property var plan: planOf(tableWidth)
    // The rows ask with the width they have: the table's, but for the moment it changes.
    function at(width) { return width === plan.table ? plan : planOf(width) }

    function planOf(table) {
        const px = Type.bodyPixels, gap = Type.columnGap, pad = Type.padding
        const user = function(id) { return stored[id] > 0 ? Math.min(stored[id] * px, table * 0.6) : 0 }
        // Above, a very long value gives way as it always did; a number never does.
        const valueMost = beside ? Infinity : Math.max(px * 16.5 < table * 0.4 ? px * 16.5 : table * 0.4, valueLeast, numberSeen)
        const value = Math.min(valueUsual, valueMost)
        const typeCut = typeShortSeen > 0 ? Math.min(typeWhole, Math.max(px * 3, typeShortSeen)) : typeWhole
        const typeLeast = Math.min(typeCut, px * 9.6)

        // Which columns show: Range while it leaves Name 7.2 em, Type while
        // both leave it 7.5, or as the user chose in the header's menu.
        const nameBeside = function(other) { return table - textStart - pad - value - other - 2 * gap }
        const rangeByRoom = rangeDeclared && nameBeside(rangeNeed) >= px * 7.2
        const range = !rangeDeclared || rangeVisibility === "hidden" ? false : rangeVisibility === "shown" ? true
                    : rangeHeld !== null ? rangeHeld === true : rangeByRoom
        const typeByRoom = range ? nameBeside(typeLeast) - rangeNeed - gap >= px * 7.5
                                 : (!rangeDeclared || rangeVisibility === "hidden") && nameBeside(typeLeast) >= px * 7.2
        const type = typeVisibility === "shown" ? true : typeVisibility === "hidden" ? false
                   : typeHeld !== null ? typeHeld === true : typeByRoom
        const shown = order.filter(function(id) { return id === "value" || (id === "range" ? range : type) })
        const last = shown[shown.length - 1] !== "value" ? shown[shown.length - 1] : ""

        // What each would have, then who gives where Name falls short: widths
        // the user gave, Name's own free room, the type's scopes, the names.
        const least = { value: beside ? value : Math.min(value, Math.max(valueLeast, numberSeen)), range: rangeNeed,
                        type: typeWhole }
        const width = {
            value: user("value") > 0 ? Math.max(least.value, user("value")) : Math.max(value, Math.min(valueWhole, valueMost)),
            range: last === "range" ? rangeNeed : Math.max(rangeNeed, user("range")),
            type: last === "type" || user("type") <= 0 ? typeWhole : Math.max(beside ? typeWhole : px * 1.5, user("type"))
        }
        const room = function() {
            return table - pad - shown.reduce(function(sum, id) { return sum + gap + width[id] }, 0)
        }
        let name = user("name") > 0 ? Math.max(pad + user("name"), beside ? nameNeed : pad + Type.nameFloor)
                                    : Math.max(Math.round(px * 14), nameNeed)
        const give = function(id, to) {
            if (shown.indexOf(id) >= 0 && name > room() && width[id] > to)
                width[id] = Math.max(to, width[id] - (name - room()))
        }
        for (const id of ["type", "range", "value"])
            if (id !== last)
                give(id, id === "value" ? Math.min(value, width.value) : least[id])
        name = Math.max(Math.min(name, nameNeed), Math.min(name, room()))
        give("type", typeCut)
        give("type", typeLeast)
        name = Math.max(0, Math.min(name, room()))

        const plan = { table: table, name: name, order: shown, last: last, needs: least, typeNeed: width.type,
                       rangeByRoom: rangeByRoom, typeByRoom: typeByRoom, cells: {}, spare: 0 }
        let x = name + gap
        for (const id of shown) {
            const wide = id === last ? Math.max(width[id], table - pad - x) : width[id]
            plan.cells[id] = { x: x, width: wide }
            x += wide + gap
        }
        plan.spare = Math.max(0, table - pad - (x - gap))
        plan.scopesCut = type && plan.cells.type.width < typeWhole - 0.5
        return plan
    }
    // The header's columns, left to right, as ColumnHeader sizes them: a line
    // moves the column on its left, those between ride along, and the last
    // text column gives, down to its whole text.
    function headerCells(table, titles) {
        const at = columns.at(table)
        const most = table * 0.6
        const name = { id: "name", x: Type.padding, width: Math.max(0, at.name - Type.padding), title: titles.name,
                       movable: false, resizable: true, max: most,
                       min: beside ? nameNeed - Type.padding : Type.nameFloor }
        return [name].concat(at.order.map(function(id) {
            const least = id === "type" ? (id === at.last ? at.typeNeed : beside ? typeWhole : Type.bodyPixels * 1.5) : at.needs[id]
            return { id: id, title: titles[id], x: at.cells[id].x, width: at.cells[id].width, movable: true,
                     resizable: id !== at.last, flex: id === at.last, min: least, max: most }
        }))
    }
}
