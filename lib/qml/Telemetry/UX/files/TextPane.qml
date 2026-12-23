// The Viewer's Text mode: numbered lines in the fixed font, wrapped or not,
// Find with every match marked, Go to line, and Copy. Only the lines on screen
// are made, so a log of 10 MB reads like a short one. Read-only. MIT.
//
// The text is selected as in an editor: one selection over all its lines, the
// pane's own, from an anchor to a caret, each a line and a column of the whole
// line. Each line on screen paints its part; the others cost nothing. Drag
// (past an edge the view scrolls on), Shift+click, double click for a word,
// triple for a line; a line number takes its line, a drag over the numbers
// lines.
//
// The host gives `content`, a FileContent; its `lines` is the model. Keys:
// arrows, Home, End, Page Up and Down move the caret, with Ctrl by words and
// to the ends of the text, with Shift they select; Esc drops the selection,
// Ctrl+C copies it (else the caret's line), Ctrl+A selects all, Ctrl+F find
// (Enter / F3 next, Shift+Enter / Shift+F3 previous), Ctrl+G go to line,
// Alt+Z wrap, Menu / Shift+F10 the menu.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: pane
    objectName: "textPane"

    required property var content
    readonly property var lines: content ? content.lines : null
    property bool wrap: false
    // The selection's lines, from the anchor's to the caret's; -1 for none.
    // Its columns are in `cursor`.
    property int anchorLine: -1
    property int lastLine: -1
    readonly property int firstSelected: Math.min(anchorLine, lastLine)
    readonly property int lastSelected: Math.max(anchorLine, lastLine)
    // The text field of the caret's line, while that line is on screen.
    property var editor: null
    readonly property int digits: Math.max(3, String(lines ? lines.lineCount : 0).length)
    readonly property real charWidth: metrics.averageCharacterWidth
    readonly property real gutterWidth: metrics.advanceWidth("0") * digits + 20

    function focusContent() { list.forceActiveFocus() }
    function openFind() { findBar.open() }
    function closeFind() { findBar.close() }
    // Whole lines, from the start of one to the end of the other.
    function selectLines(from, to) {
        if (!lines || from < 0 || to < 0 || lines.lineCount === 0) {
            anchorLine = -1
            lastLine = -1
        } else if (from <= to) {
            cursor.select(from, 0, to, cursor.lengthOf(to))
        } else {
            cursor.select(from, cursor.lengthOf(from), to, 0)
        }
    }
    // The selection exactly, else the caret's line.
    function copy() {
        if (anchorLine >= 0)
            Clipboard.setText(cursor.selectedText())
        else if (list.currentIndex >= 0)
            Clipboard.setText(lines.lineText(list.currentIndex))
    }
    // The caret to the start of the line, and the line into view.
    function showLine(line) {
        if (line < 0)
            return
        cursor.select(line, 0, line, 0)
        cursor.reveal()
    }
    function findNext(forward) {
        if (findBar.text.length === 0) {
            lines.clearFind()
            findBar.message = ""
            return
        }
        findBar.message = lines.find(findBar.text, findBar.matchCase, forward, Math.max(0, list.currentIndex))
        const line = lines.matchLine
        showLine(line)
        const item = line >= 0 ? list.itemAtIndex(line) : null
        if (item && item.currentMatch >= 0) {
            cursor.select(line, item.currentMatch, line, item.currentMatch)
            cursor.reveal()
        }
    }
    function openGoto() {
        gotoBar.visible = true
        gotoProblem.text = ""
        Qt.callLater(function() {
            // Closed again meanwhile: a hidden field would keep the keyboard.
            if (!gotoBar.visible)
                return
            gotoField.forceActiveFocus()
            gotoField.selectAll()
        })
    }
    function closeGoto() {
        gotoBar.visible = false
        list.forceActiveFocus()
    }

    FontMetrics {
        id: metrics
        font.family: Type.fixedFamily
    }

    // The caret and the selection's columns (UTF-16 units of the whole line),
    // and what moves them by the mouse and the keys.
    QtObject {
        id: cursor

        property int anchorColumn: 0
        property int line: 0
        property int column: 0
        // Where Up and Down aim, kept over shorter lines.
        property real goalX: -1
        readonly property bool forward: pane.anchorLine < pane.lastLine
                                        || (pane.anchorLine === pane.lastLine && anchorColumn <= column)
        readonly property int firstColumn: forward ? anchorColumn : column
        readonly property int lastColumn: forward ? column : anchorColumn
        // A drag: what it takes ("char", "word" or "line") and from where.
        property string drag: ""
        property var origin: null
        property int clicks: 0
        property double pressedAt: 0
        property point pressedAtPoint
        // What a screen reader is told: "3 lines selected".
        readonly property string spoken: {
            if (pane.anchorLine < 0)
                return ""
            if (pane.firstSelected !== pane.lastSelected)
                return qsTr("%1 lines selected").arg(pane.lastSelected - pane.firstSelected + 1)
            // Characters as a reader counts them: a surrogate pair is one.
            let count = lastColumn - firstColumn
            if (count <= 10000)
                count = selectedText().replace(/[\ud800-\udbff][\udc00-\udfff]/g, "_").length
            return count === 1 ? qsTr("1 character selected") : qsTr("%1 characters selected").arg(count)
        }

        function announce() {
            if (spoken.length > 0)
                list.Accessible.announce(spoken)
        }
        function reset() {
            pane.anchorLine = -1
            pane.lastLine = -1
            line = 0
            column = 0
            goalX = -1
            drag = ""
            if (list.count > 0)
                list.currentIndex = 0
        }
        function lengthOf(at) {
            const item = list.itemAtIndex(at)
            return item ? item.line.length + item.hidden : pane.lines.lineText(at).length
        }
        // The one place the caret and the selection change.
        function select(fromLine, fromColumn, toLine, toColumn) {
            anchorColumn = fromColumn
            column = toColumn
            line = toLine
            goalX = -1
            list.currentIndex = toLine
            const empty = fromLine === toLine && fromColumn === toColumn
            pane.anchorLine = empty ? -1 : fromLine
            pane.lastLine = empty ? -1 : toLine
            const item = list.itemAtIndex(toLine)
            pane.editor = item ? item.field : null
        }
        // The caret moved; with extend the selection goes with it.
        function move(toLine, toColumn, extend) {
            if (!extend)
                select(toLine, toColumn, toLine, toColumn)
            else if (pane.anchorLine >= 0)
                select(pane.anchorLine, anchorColumn, toLine, toColumn)
            else
                select(line, column, toLine, toColumn)
        }
        function selectedText() {
            const first = pane.firstSelected, last = pane.lastSelected
            if (first === last)
                return pane.lines.lineText(first).substring(firstColumn, lastColumn)
            const between = last - first > 1 ? pane.lines.linesText(first + 1, last - 1) + "\n" : ""
            return pane.lines.lineText(first).substring(firstColumn) + "\n" + between
                    + pane.lines.lineText(last).substring(0, lastColumn)
        }

        // The line's row, made and in view.
        function rowAt(at) {
            list.positionViewAtIndex(at, ListView.Contain)
            list.forceLayout()
            return list.itemAtIndex(at)
        }
        function clampY(y) {
            return Math.max(list.originY, Math.min(list.originY + list.contentHeight - list.height, y))
        }
        function clampX(x) {
            return Math.max(0, Math.min(list.contentWidth - list.width, x))
        }
        // Scrolls until the caret shows, down and sideways.
        function reveal() {
            const item = rowAt(line)
            if (!item)
                return
            pane.editor = item.field
            const at = item.field.positionToRectangle(Math.min(column, item.line.length))
            const top = item.y + item.field.y + at.y
            if (top - 3 < list.contentY)
                list.contentY = clampY(top - 3)
            else if (top + at.height + 3 > list.contentY + area.height)
                list.contentY = clampY(top + at.height + 3 - area.height)
            if (pane.wrap)
                return
            const x = item.field.x + at.x, margin = pane.charWidth * 4
            if (x - margin < list.contentX)
                list.contentX = x - margin <= pane.gutterWidth ? 0 : x - margin
            else if (x + margin > list.contentX + area.width)
                list.contentX = clampX(x + margin - area.width)
        }

        // The line and column under a point of the view; past an edge, at it.
        function under(x, y) {
            list.forceLayout()
            const down = list.contentY + Math.max(0, Math.min(area.height - 1, y))
            let at = list.indexAt(list.contentX + 1, down)
            if (at < 0)
                at = down > list.originY + list.contentHeight / 2 ? list.count - 1 : 0
            const item = list.itemAtIndex(at)
            if (!item)
                return null
            const field = item.field
            const tx = list.contentX + x - item.x - field.x
            const ty = Math.max(0, Math.min(field.contentHeight - 1, down - item.y - field.y))
            let col = field.positionAt(tx, ty)
            // Past the shown end of a longer line: its whole length.
            if (item.hidden > 0 && col >= item.line.length
                    && tx > field.positionToRectangle(item.line.length).x + pane.charWidth)
                col = item.line.length + item.hidden
            return { "line": at, "column": col, "item": item, "x": tx }
        }
        // Space, punctuation, or part of a word.
        function kind(character) {
            if (/\s/.test(character))
                return 0
            return /[!-\/:-@\[-\^`{-~\u00a1\u00a7\u00ab\u00b6\u00b7\u00bb\u00bf\u2010-\u205e\u3001-\u303f]/.test(character) ? 1 : 2
        }
        // The run of one kind around the character under the pointer.
        function wordAt(spot) {
            const text = spot.item.line
            if (text.length === 0)
                return [0, 0]
            let i = spot.column
            if (i > 0 && (i >= text.length || spot.x < spot.item.field.positionToRectangle(i).x))
                --i
            i = Math.min(i, text.length - 1)
            const of = kind(text[i])
            let from = i, to = i + 1
            while (from > 0 && kind(text[from - 1]) === of)
                --from
            while (to < text.length && kind(text[to]) === of)
                ++to
            return [from, to]
        }

        function press(x, y, modifiers) {
            const spot = under(x, y)
            if (!spot)
                return
            const numbers = list.contentX + x < pane.gutterWidth
            const now = Date.now()
            const again = now - pressedAt <= Application.styleHints.mouseDoubleClickInterval
                          && Math.abs(x - pressedAtPoint.x) < 8 && Math.abs(y - pressedAtPoint.y) < 8
            clicks = again && !(modifiers & Qt.ShiftModifier) ? clicks % 3 + 1 : 1
            pressedAt = now
            pressedAtPoint = Qt.point(x, y)
            if (numbers) {
                drag = "line"
                origin = !(modifiers & Qt.ShiftModifier) ? spot.line : pane.anchorLine >= 0 ? pane.anchorLine : line
                pane.selectLines(origin, spot.line)
                // An empty line has nothing to select, but takes the caret.
                if (pane.anchorLine < 0)
                    move(spot.line, 0, false)
            } else if (modifiers & Qt.ShiftModifier) {
                drag = "char"
                origin = pane.anchorLine >= 0 ? [pane.anchorLine, anchorColumn] : [line, column]
                extendTo(spot)
            } else if (clicks === 2) {
                drag = "word"
                const word = wordAt(spot)
                origin = [spot.line, word[0], word[1]]
                select(spot.line, word[0], spot.line, word[1])
            } else if (clicks === 3) {
                drag = "line"
                origin = spot.line
                pane.selectLines(spot.line, spot.line)
            } else {
                drag = "char"
                origin = [spot.line, spot.column]
                move(spot.line, spot.column, false)
            }
        }
        function extendTo(spot) {
            if (!spot)
                return
            if (drag === "char") {
                select(origin[0], origin[1], spot.line, spot.column)
            } else if (drag === "line") {
                pane.selectLines(origin, spot.line)
            } else if (drag === "word") {
                const word = wordAt(spot)
                if (spot.line < origin[0] || (spot.line === origin[0] && word[0] < origin[1]))
                    select(origin[0], origin[2], spot.line, word[0])
                else
                    select(origin[0], origin[1], spot.line,
                           spot.line === origin[0] ? Math.max(word[1], origin[2]) : word[1])
            }
        }
        // A right click inside the selection keeps it, outside moves the caret.
        function context(x, y) {
            const spot = under(x, y)
            if (!spot)
                return
            const numbers = list.contentX + x < pane.gutterWidth
            const inside = pane.anchorLine >= 0 && spot.line >= pane.firstSelected && spot.line <= pane.lastSelected
                           && (numbers || ((spot.line > pane.firstSelected || spot.column >= firstColumn)
                                           && (spot.line < pane.lastSelected || spot.column <= lastColumn)))
            if (!inside)
                move(spot.line, numbers ? 0 : spot.column, false)
        }

        // A caret may stand before a column: not inside a surrogate pair or
        // between a letter and its marks, as the text's own layout says.
        function stops(field, at) {
            const box = field.positionToRectangle(at)
            return field.positionAt(box.x, box.y + box.height / 2) === at
        }
        function step(right, words, extend) {
            if (!extend && !words && pane.anchorLine >= 0) {
                if (right)
                    move(pane.lastSelected, lastColumn, false)
                else
                    move(pane.firstSelected, firstColumn, false)
                reveal()
                return
            }
            const item = rowAt(line)
            if (!item)
                return
            const text = item.line, length = text.length + item.hidden
            let toLine = line, to = column
            if (right) {
                if (to >= length) {
                    if (line < list.count - 1) {
                        ++toLine
                        to = 0
                    }
                } else if (to >= text.length) {
                    to = length
                } else if (words) {
                    const of = kind(text[to])
                    while (of !== 0 && to < text.length && kind(text[to]) === of)
                        ++to
                    while (to < text.length && kind(text[to]) === 0)
                        ++to
                } else {
                    ++to
                    while (to < text.length && !stops(item.field, to))
                        ++to
                }
            } else if (to === 0) {
                if (line > 0) {
                    --toLine
                    to = lengthOf(toLine)
                }
            } else if (to > text.length) {
                to = text.length
            } else if (words) {
                while (to > 0 && kind(text[to - 1]) === 0)
                    --to
                const of = to > 0 ? kind(text[to - 1]) : 0
                while (to > 0 && kind(text[to - 1]) === of)
                    --to
            } else {
                --to
                while (to > 0 && !stops(item.field, to))
                    --to
            }
            move(toLine, to, extend)
            reveal()
        }
        // One row of the screen up or down: within a wrapped line, else to the
        // next line.
        function vertical(by, extend) {
            let item = rowAt(line)
            if (!item)
                return
            const at = item.field.positionToRectangle(Math.min(column, item.line.length))
            const aim = goalX >= 0 ? goalX : at.x
            const y = at.y + (by > 0 ? at.height * 1.5 : -at.height * 0.5)
            let toLine = line, to = 0
            if (y > 0 && y < item.field.contentHeight) {
                to = item.field.positionAt(aim, y)
            } else if (line + by < 0 || line + by >= list.count) {
                to = by > 0 ? item.line.length + item.hidden : 0
            } else {
                toLine = line + by
                item = rowAt(toLine)
                if (!item)
                    return
                to = item.field.positionAt(aim, by > 0 ? at.height / 2 : item.field.contentHeight - at.height / 2)
            }
            move(toLine, to, extend)
            goalX = aim
            reveal()
        }
        function page(by, extend) {
            const height = metrics.height + 6
            const rows = Math.max(1, Math.floor(area.height / height) - 1)
            list.contentY = clampY(list.contentY + by * rows * height)
            for (let i = 0; i < rows; ++i)
                vertical(by, extend)
        }
        // The caret's keys; false for another key.
        function key(event) {
            const extend = (event.modifiers & Qt.ShiftModifier) !== 0
            const control = (event.modifiers & Qt.ControlModifier) !== 0
            if ((event.modifiers & Qt.AltModifier) || list.count === 0)
                return false
            switch (event.key) {
            case Qt.Key_Left:
                step(false, control, extend)
                break
            case Qt.Key_Right:
                step(true, control, extend)
                break
            case Qt.Key_Up:
                vertical(-1, extend)
                break
            case Qt.Key_Down:
                vertical(1, extend)
                break
            case Qt.Key_PageUp:
                page(-1, extend)
                break
            case Qt.Key_PageDown:
                page(1, extend)
                break
            case Qt.Key_Home:
                move(control ? 0 : line, 0, extend)
                reveal()
                break
            case Qt.Key_End: {
                const last = control ? list.count - 1 : line
                move(last, lengthOf(last), extend)
                reveal()
                break
            }
            default:
                return false
            }
            if (extend)
                announce()
            return true
        }
    }

    Connections {
        target: pane.lines
        function onTextChanged() { cursor.reset() }
    }
    onLinesChanged: cursor.reset()

    Shortcut {
        sequence: "Ctrl+F"
        // Only while the text has the keyboard: elsewhere these keys are others'.
        enabled: pane.visible && pane.activeFocus
        onActivated: findBar.open()
    }
    Shortcut {
        sequence: "F3"
        enabled: pane.visible && pane.activeFocus && findBar.text.length > 0
        onActivated: pane.findNext(true)
    }
    Shortcut {
        sequence: "Shift+F3"
        enabled: pane.visible && pane.activeFocus && findBar.text.length > 0
        onActivated: pane.findNext(false)
    }
    Shortcut {
        sequence: "Ctrl+G"
        enabled: pane.visible && pane.activeFocus
        onActivated: pane.openGoto()
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: pane.visible && pane.activeFocus && !findBar.field.activeFocus && !gotoField.activeFocus
        onActivated: pane.copy()
    }
    Shortcut {
        sequence: "Ctrl+A"
        enabled: pane.visible && pane.activeFocus && !findBar.field.activeFocus && !gotoField.activeFocus
        onActivated: pane.selectLines(0, pane.lines.lineCount - 1)
    }
    Shortcut {
        sequence: "Alt+Z"
        enabled: pane.visible && pane.activeFocus
        onActivated: pane.wrap = !pane.wrap
    }

    Menu {
        id: contextMenu
        objectName: "textMenu"
        MenuItem {
            text: qsTr("&Copy\tCtrl+C")
            onTriggered: pane.copy()
        }
        MenuItem {
            text: qsTr("Copy &line")
            enabled: list.currentIndex >= 0
            onTriggered: Clipboard.setText(pane.lines.lineText(list.currentIndex))
        }
        MenuItem {
            text: qsTr("Copy &all")
            onTriggered: Clipboard.setText(pane.lines.linesText(0, pane.lines.lineCount - 1))
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("&Find…\tCtrl+F")
            onTriggered: findBar.open()
        }
        MenuItem {
            text: qsTr("&Go to line…\tCtrl+G")
            onTriggered: pane.openGoto()
        }
        MenuItem {
            text: qsTr("Select a&ll\tCtrl+A")
            onTriggered: pane.selectLines(0, pane.lines.lineCount - 1)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "textWrap"
            text: qsTr("&Wrap lines\tAlt+Z")
            checkable: true
            checked: pane.wrap
            onTriggered: pane.wrap = checked
        }
        onClosed: list.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        FindBar {
            id: findBar
            objectName: "textFind"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            caseOption: true
            // Past the cap a match has no number: only how many there are at least.
            countText: !pane.lines || pane.lines.matchCount === 0 ? ""
                     : pane.lines.matchesCapped && pane.lines.matchIndex === 0 ? qsTr("%1+ matches").arg(pane.lines.matchCount)
                     : pane.lines.matchesCapped ? qsTr("%1 of %2+").arg(pane.lines.matchIndex).arg(pane.lines.matchCount)
                     : qsTr("%1 of %2").arg(pane.lines.matchIndex).arg(pane.lines.matchCount)
            onFindRequested: function(forward) { pane.findNext(forward) }
            onClosed: {
                pane.lines.clearFind()
                list.forceActiveFocus()
            }
        }

        // Go to line (Ctrl+G).
        RowLayout {
            id: gotoBar
            objectName: "textGotoBar"
            visible: false
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.bottomMargin: Type.tight
            spacing: Type.padding
            Label {
                text: qsTr("Go to line")
                color: Theme.textSecondary
            }
            TextField {
                id: gotoField
                objectName: "textGotoField"
                Layout.preferredWidth: 160
                font.family: Type.fixedFamily
                placeholderText: qsTr("120, or end")
                Accessible.name: qsTr("Line to go to")
                onAccepted: {
                    const line = pane.lines.lineFor(text)
                    if (line < 0) {
                        gotoProblem.text = qsTr("No line %1: the text has %2").arg(text)
                            .arg(pane.lines.lineCount === 1 ? qsTr("1 line") : qsTr("%1 lines").arg(pane.lines.lineCount))
                        return
                    }
                    pane.showLine(line)
                    pane.closeGoto()
                }
                Keys.onEscapePressed: pane.closeGoto()
            }
            Label {
                id: gotoProblem
                objectName: "textGotoProblem"
                Layout.fillWidth: true
                color: Theme.error
                elide: Text.ElideRight
                Accessible.role: Accessible.AlertMessage
            }
            ToolButton {
                flat: true
                implicitWidth: Type.rowHeight
                implicitHeight: Type.rowHeight
                text: qsTr("×")
                Accessible.name: qsTr("Close Go to line")
                onClicked: pane.closeGoto()
            }
        }

        ListView {
            id: list
            objectName: "textLines"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            focus: true
            activeFocusOnTab: true
            // The keys move the caret, and the caret says what shows.
            keyNavigationEnabled: false
            highlightFollowsCurrentItem: false
            // The mouse selects; touch still flicks.
            acceptedButtons: Qt.NoButton
            boundsBehavior: Flickable.StopAtBounds
            // No pool across a hidden tab: a row taken back from it kept the
            // line it showed before.
            reuseItems: pane.visible
            // Only while the text is shown: a hidden tab keeps no rows.
            model: pane.visible ? pane.lines : null
            // Unwrapped, as wide as the longest line; wrapped, as wide as the view.
            contentWidth: pane.wrap ? width : Math.max(width, pane.gutterWidth + pane.charWidth * (pane.lines ? pane.lines.longestLine : 0) + 24)
            flickableDirection: pane.wrap ? Flickable.VerticalFlick : Flickable.HorizontalAndVerticalFlick
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Text, %1").arg(pane.lines && pane.lines.lineCount === 1 ? qsTr("1 line")
                                                                                       : qsTr("%1 lines").arg(pane.lines ? pane.lines.lineCount : 0))
            // What is selected, and how it begins.
            Accessible.description: cursor.spoken.length === 0 ? ""
                    : qsTr("%1: %2").arg(cursor.spoken).arg(pane.lines.lineText(pane.firstSelected)
                                                            .substr(cursor.firstColumn, 200))
            // Shown again, the caret is where it was.
            onCountChanged: if (count > 0) Qt.callLater(function() { list.currentIndex = Math.min(cursor.line, list.count - 1) })
            onContentXChanged: if (area.pressed) cursor.extendTo(cursor.under(area.mouseX, area.mouseY))
            onContentYChanged: if (area.pressed) cursor.extendTo(cursor.under(area.mouseX, area.mouseY))
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                    contextMenu.popup(list, 16, 16)
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape && pane.anchorLine >= 0) {
                    pane.selectLines(-1, -1)
                    event.accepted = true
                } else {
                    event.accepted = cursor.key(event)
                }
            }
            // Scroll bars whenever there is more than shows, as Hex has them.
            ScrollBar.vertical: ScrollBar {
                id: downBar
                policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            ScrollBar.horizontal: ScrollBar {
                id: acrossBar
                policy: !pane.wrap && list.contentWidth > list.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

            // The mouse over the text, the scroll bars left free.
            MouseArea {
                id: area
                parent: list
                width: list.width - (downBar.policy === ScrollBar.AlwaysOn ? downBar.width : 0)
                height: list.height - (acrossBar.policy === ScrollBar.AlwaysOn ? acrossBar.height : 0)
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                cursorShape: list.contentX + mouseX < pane.gutterWidth ? Qt.ArrowCursor : Qt.IBeamCursor
                onPressed: function(mouse) {
                    list.forceActiveFocus()
                    if (mouse.button === Qt.LeftButton)
                        cursor.press(mouse.x, mouse.y, mouse.modifiers)
                }
                onPositionChanged: function(mouse) {
                    if (pressedButtons & Qt.LeftButton)
                        cursor.extendTo(cursor.under(mouse.x, mouse.y))
                }
                onReleased: function(mouse) {
                    if (mouse.button === Qt.LeftButton) {
                        cursor.drag = ""
                        cursor.announce()
                    }
                }
                onCanceled: cursor.drag = ""
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) {
                        cursor.context(mouse.x, mouse.y)
                        contextMenu.popup(area, mouse.x, mouse.y)
                    }
                }
            }
            // A drag past an edge scrolls on, the faster the further.
            Timer {
                interval: 30
                repeat: true
                running: (area.pressedButtons & Qt.LeftButton) !== 0
                function pace(past) {
                    return past === 0 ? 0 : Math.sign(past) * Math.min(400, 4 + Math.abs(past) / 2)
                }
                onTriggered: {
                    const down = area.mouseY < 0 ? area.mouseY : Math.max(0, area.mouseY - area.height)
                    const across = pane.wrap ? 0 : area.mouseX < 0 ? area.mouseX : Math.max(0, area.mouseX - area.width)
                    if (down !== 0)
                        list.contentY = cursor.clampY(list.contentY + pace(down))
                    if (across !== 0)
                        list.contentX = cursor.clampX(list.contentX + pace(across))
                }
            }

            delegate: Item {
                id: lineItem
                required property int index
                required property int number
                required property string line
                required property var matches
                required property int currentMatch
                required property int hidden
                readonly property bool selected: pane.anchorLine >= 0 && index >= pane.firstSelected && index <= pane.lastSelected
                readonly property bool current: ListView.isCurrentItem
                readonly property Item field: lineText
                // This line's part of the selection, in what is shown of it.
                readonly property int selectionFrom: !selected ? -1 : index === pane.firstSelected ? Math.min(cursor.firstColumn, line.length) : 0
                readonly property int selectionTo: !selected ? -1 : index === pane.lastSelected ? Math.min(cursor.lastColumn, line.length) : line.length
                function paint() {
                    if (selectionFrom >= 0 && selectionTo > selectionFrom)
                        lineText.select(selectionFrom, selectionTo)
                    else
                        lineText.deselect()
                }
                onSelectionFromChanged: paint()
                onSelectionToChanged: paint()
                Component.onCompleted: paint()

                width: list.contentWidth
                height: Math.max(metrics.height + 6, lineText.contentHeight + 6)
                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("Line %1: %2").arg(number).arg(line)
                ListView.onReused: {
                    if (pane.editor === lineText)
                        pane.editor = null
                    paint()
                }

                // The caret's line.
                Rectangle {
                    anchors.fill: parent
                    color: lineItem.current ? Theme.stateHover : "transparent"
                }
                // A selected line's number stands on the selection's colour.
                Loader {
                    active: lineItem.selected
                    sourceComponent: Rectangle {
                        width: pane.gutterWidth - 6
                        height: lineItem.height
                        color: Theme.stateSelected
                    }
                }
                Label {
                    id: gutter
                    width: pane.gutterWidth - 12
                    height: parent.height
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignTop
                    topPadding: 3
                    font.family: Type.fixedFamily
                    color: lineItem.selected ? Theme.selectedForeground : Theme.textMuted
                    text: lineItem.number
                    Accessible.ignored: true
                }
                // Find's matches under the text, the current one stronger; where the
                // selection covers one, its outline over the selection.
                Repeater {
                    model: lineItem.matches
                    delegate: Rectangle {
                        required property var modelData
                        // Read again whenever the line is laid out again (wrap, width).
                        readonly property rect from: (lineText.width, lineText.contentHeight,
                                                      lineText.positionToRectangle(modelData[0]))
                        readonly property rect to: (lineText.width, lineText.contentHeight,
                                                    lineText.positionToRectangle(modelData[0] + modelData[1]))
                        readonly property bool covered: lineItem.selectionFrom < modelData[0] + modelData[1]
                                                        && lineItem.selectionTo > modelData[0]
                        z: covered ? 1 : 0
                        x: lineText.x + from.x
                        y: lineText.y + from.y
                        width: Math.max(2, to.y === from.y ? to.x - from.x : lineText.width - from.x)
                        height: from.height
                        radius: 2
                        color: covered ? "transparent" : modelData[0] === lineItem.currentMatch ? Theme.selectionFill : Theme.infoContainer
                        border.width: covered ? (modelData[0] === lineItem.currentMatch ? 2 : 1)
                                              : modelData[0] === lineItem.currentMatch ? 0 : 1
                        border.color: covered ? Theme.selectedForeground : Theme.info
                    }
                }
                TextEdit {
                    id: lineText
                    x: pane.gutterWidth
                    y: 3
                    width: pane.wrap ? lineItem.width - pane.gutterWidth - 8 : implicitWidth
                    readOnly: true
                    // The pane selects and has the keyboard; the field only paints.
                    selectByMouse: false
                    activeFocusOnPress: false
                    persistentSelection: true
                    textFormat: TextEdit.PlainText
                    wrapMode: pane.wrap ? TextEdit.WrapAnywhere : TextEdit.NoWrap
                    font.family: Type.fixedFamily
                    // A tab to the next multiple of eight columns, as the width is counted.
                    tabStopDistance: pane.charWidth * 8
                    color: Theme.textPrimary
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.selectedForeground
                    text: lineItem.line
                    onTextChanged: lineItem.paint()
                }
                // A selected empty line has no characters to paint.
                Loader {
                    x: lineText.x
                    y: lineText.y
                    active: lineItem.selected && lineItem.line.length === 0 && lineItem.index < pane.lastSelected
                    sourceComponent: Rectangle {
                        objectName: "textEmptyMark"
                        width: pane.charWidth
                        height: metrics.height
                        color: Theme.selectionFill
                    }
                }
                // The caret, while the text has the keyboard: made for its line only.
                Loader {
                    z: 2
                    active: lineItem.current && list.activeFocus
                    sourceComponent: Rectangle {
                        readonly property rect at: (lineText.width, lineText.contentHeight, lineText.text,
                                                    lineText.positionToRectangle(Math.min(cursor.column, lineText.length)))
                        objectName: "textCaret"
                        x: lineText.x + at.x
                        y: lineText.y + at.y
                        width: 1
                        height: at.height
                        color: Theme.textPrimary
                    }
                }
                // A line longer than is shown says how much more it has; Copy takes it whole.
                Label {
                    visible: lineItem.hidden > 0
                    x: lineText.x + lineText.width + 8
                    y: lineText.y
                    font.pointSize: Type.caption
                    color: Theme.textMuted
                    text: visible ? qsTr("… %1 more characters").arg(lineItem.hidden) : ""
                }
                // The current match's characters over its fill, in the selected
                // foreground: the line's own colour is too faint on the selection.
                Text {
                    readonly property int length: {
                        for (let i = 0; i < lineItem.matches.length; ++i)
                            if (lineItem.matches[i][0] === lineItem.currentMatch)
                                return lineItem.matches[i][1]
                        return 0
                    }
                    readonly property rect at: (lineText.width, lineText.contentHeight,
                                                lineItem.currentMatch >= 0 ? lineText.positionToRectangle(lineItem.currentMatch)
                                                                           : Qt.rect(0, 0, 0, 0))
                    visible: lineItem.currentMatch >= 0 && length > 0
                    x: lineText.x + at.x
                    y: lineText.y + at.y
                    textFormat: Text.PlainText
                    font: lineText.font
                    color: Theme.selectedForeground
                    text: visible ? lineItem.line.substr(lineItem.currentMatch, length) : ""
                    Accessible.ignored: true
                }
            }
        }
    }
}
