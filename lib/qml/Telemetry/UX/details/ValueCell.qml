// One value in Details' and the Batch's tables, and the Watchlist's editor: a
// value until it is opened, then edited in place (family spec C). The owner
// gives it the row's roles and the way to write text into the row; edits are
// live. Pure QML, so a host needs none of the module's C++ types for it. MIT.
//
// Keys while open (WL-9 C2, the same in Details and the Watchlist): Enter keeps
// the value and closes; on text that is no value Enter (and Ctrl+Enter) is
// refused - the editor stays open, its border and line 2 in the error colour,
// and the refusal is announced. Esc, Tab, Shift+Tab and a click away always
// leave, whatever the text: Esc puts back the value the cell had when it was
// opened; Tab and a click keep a value, and with text that is no value the
// Watchlist holds it (textHeld) while Details puts back the opened value and
// says "Not changed: “300” · u8 takes 0 to 255." under the cell. Tab and
// Shift+Tab also ask the owner for the next or previous cell (tabbed).
// Ctrl+Enter keeps the value and goes on to the owner (Apply, Execute or
// Call), never from text that is no value.
//
// Draft mode (the Watchlist): with `commitText` set the cell edits a draft.
// Typing only asks `checkText`; keeping it (Enter, Tab, focus going elsewhere,
// a choice) calls `commitText(text)` once when the text is a value and differs
// from what the cell was opened with; Escape calls nothing. Closed, the cell
// shows a text the owner holds (heldText, struck through with the error glyph,
// its reason under it, the way back in its tooltip: heldHint), a write under
// way (pendingText, with a progress line after 400 ms), or its value - a
// bool's or an enum's word with its code in the secondary colour (valueWord,
// valueCode). Opened again, a held text is edited as it was typed, and any
// value left in it is written, the device's own too: only a write lets go.
import QtQuick
import QtQuick.Controls
// The editor is drawn here (22 px, a 1 px outline): Basic takes that in every
// host style, where a native style refuses a custom background.
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: cell

    // The row's roles.
    property string name: ""
    // The row's name, as a host's check finds a cell by it.
    readonly property string scalarName: name
    property string value: ""
    // The value as the closed cell draws it, with as many digits after the point as the device says; "" where that is
    // value, which is whole: in the tooltip and, as editorText, in the editor.
    property string rounded: ""
    property string typeText: ""
    property string detail: ""
    property bool isAggregate: false
    property int childCount: 0
    property int loadedCount: 0
    property bool editable: false
    property string editorText: ""
    property string editorKind: "text"
    property var editorChoices: []
    property bool choicesTruncated: false
    // The default its device declares, as the editor takes it ("1" for Run):
    // its entry in an enum's or a bool's list says "default" (VL-3 R7).
    property string defaultText: ""
    property string canonicalText: ""
    // What the cell says while its text is no value: "u8 takes 0 to 255."
    property string takes: ""
    // The device's declarations (VL-1): the unit, in its own slot right of
    // the value and outside the editor, so the editor grows leftwards and the
    // unit stays in sight; the range and default while the text is valid
    // ("Range 100 to 10000 Hz · default 1000"); and where the value shown
    // falls against the range (-1 below, 1 above, 2 outside: NaN) with its
    // words, under the closed cell in the warning colour with its glyph.
    property string unit: ""
    property string limitsHint: ""
    // The device's range held to a typed text before it is sent: the
    // owner's function gives the refusal, or "" when the device takes it.
    property var limitsCheck: null
    // function(text, direction): the text moved by the step the device
    // declares (VL-2), held to its range; "" where it declares none. The
    // arrow keys and the wheel over the open editor step by it; nothing is
    // sent until the text is kept.
    property var stepText: null
    // The open value has a step to move by: asked once as it opens.
    readonly property bool steps: open && typeof stepText === "function"
                                  && String(stepText(editorText, 1)).length > 0
    // The step as the range line says it ("step 0.5"), for the editor's
    // description (VL-3d K1).
    readonly property string stepWords: {
        const found = /(?:^|\u00b7 )[Ss]tep ([^ \u00b7]+)/.exec(limitsHint)
        return found ? found[1] : ""
    }
    property string rangeRefusal: ""
    // The text check() last saw and what it takes from it: the same, or the
    // number without its unit (Q2).
    property string takenFrom: ""
    property string takenText: ""
    property int beyond: 0
    property string beyondWords: ""
    // The unit slot's width: the cell's own unit, or the widest of a
    // column's when its owner sets it, so the units start at one x.
    readonly property real ownUnitWidth: unit.length > 0 ? Math.ceil(unitMetrics.advanceWidth) : 0
    property real unitWidth: ownUnitWidth
    readonly property real unitSlot: unitWidth > 0 && !isAggregate ? unitWidth + Type.groupSpacing : 0
    readonly property bool outOfRange: beyond !== 0 && !isAggregate
    // Those words, or the type's when the owner gives none.
    readonly property string takesText: takes.length > 0 ? takes : qsTr("Enter a value of type %1.").arg(typeText)
    // How far left of the cell its editor may grow over the owner's spare
    // room (the Name column's), so a long value shows whole while edited; 0
    // keeps the editor in the cell. The right edge stays on the cell's.
    property real editorRoom: 0
    // Codes in hexadecimal beside the names, "Idle (0x00)", as the
    // Watchlist shows them in its hex form; decimal otherwise.
    property bool hexCodes: false
    // The row is selected: its text is on the selection colour.
    property bool highlighted: false
    // From an earlier run (family spec A6): italic and muted, the note in the
    // tooltip ("from the call at 14:02:11; values changed since").
    property bool stale: false
    property string staleNote: ""
    // A bool's or an enum's word and its code in the row's format (WL-9 B2):
    // "Idle" and "2" show as "Idle (2)", the code in the secondary colour and
    // never elided. Empty: the value as it is.
    property string valueWord: ""
    property string valueCode: ""
    // A text the owner holds in the row (WL-9 C4): one the device refused, or
    // one that is no value left by Tab or a click; and why, under it.
    property string heldText: ""
    property string heldReason: ""
    // The way back, at the end of the held text's tooltip: "F2 to change it
    // · Esc drops it" (the owner's keys).
    property string heldHint: ""
    // A write under way (WL-9 C5): the text written, shown in the secondary
    // colour until the outcome, with a progress line after 400 ms.
    property string pendingText: ""
    readonly property bool pending: pendingText.length > 0
    readonly property bool held: heldText.length > 0 && !pending
    // A quiet line under the closed cell: "Not applied · device holds 3"
    // after Details' Apply was refused (WL-9 C4).
    property string standingNote: ""
    // The value's own width, for an owner whose column grows to its widest.
    // Measured from the text, never from the elided label, so a narrow column
    // never reports a narrow value.
    readonly property real textWidth: isAggregate ? 0 : Math.ceil(shownMetrics.advanceWidth) + unitSlot
    // Its editor has the keyboard.
    readonly property bool typing: input.activeFocus || choice.activeFocus || choice.popup.activeFocus
    // Nothing opens: changes are off, or the owner is busy. The value stays.
    property bool locked: false
    // Writes text into the row; returns whether the text is a value. function(text,
    // back): back is true for the value from before, which the owner gets again.
    property var setText: null
    // Loads the next 128 members of a large struct or array.
    property var loadMore: null
    // A branch row: open (its members show below) or folded. A folded branch
    // shows its summary in the Value column and over the Name's spare room.
    property bool expanded: false
    property var summaryParts: []
    // The parts as they are drawn, with so many digits; [] where those are summaryParts.
    property var summaryRounded: []
    property string summaryKind: ""
    // Elements or members under a branch (an array shown as ranges holds more than childCount); -1: childCount.
    property int itemCount: -1
    // The width of what the cell shows now: its editor and a held text grow leftwards over the owner's room.
    readonly property real editorWidth: !open ? (held ? Math.max(width, heldRow.width) : width)
                                              : (choices && !manualCode ? choice.width : input.width)
    // The words a folded branch shows now, for the row's accessible description.
    readonly property string summaryShown: summary.visible ? summary.text : ''
    // Draft mode (see above): null keeps the live setText.
    property var commitText: null
    // {ok, preview, error} for a typed text, in draft mode.
    property var checkText: null
    // The owner's quiet line under the open cell, and its hover tooltip.
    property string note: ""
    property string noteDetail: ""
    // False: the owner calls begin() itself (the Watchlist's double-click).
    property bool openOnClick: true
    // A choice opens with its list shown (Details); false: closed, Space or a click opens it.
    property bool listOpensOnBegin: true
    // The value changed on the device since it was last shown: Theme.info.
    property bool changed: false
    // No value yet - not read, not called - shows as "–", muted.
    readonly property bool noValue: !isAggregate && value === "–"
    // The value differs from the one shown before the action that just
    // ended (a read, a call, a run): the cell flashes once, a fading accent
    // fill of 600 ms, so the user sees what changed. updatedAt is when the
    // owner's rows were made again; a cell made later than a second after
    // (a branch opened afterwards) does not flash.
    property bool updated: false
    property double updatedAt: 0
    // No fading: the value simply shows.
    // Motion's when the host registered the module's C++ types; a bare cell or
    // line works without them.
    property bool reducedMotion: typeof Motion !== "undefined" && Motion.reduced
    // How many times the cell has flashed, for a host's check.
    property int flashes: 0
    readonly property bool flashing: flashAnimation.running
    function flash() {
        if (reducedMotion)
            return
        ++flashes
        flashAnimation.restart()
    }
    // Once for each time the owner's rows were made again, however the cell
    // came to show the row (made, or reused from the rows before).
    property double flashedFor: 0
    function maybeFlash() {
        if (updated && !isAggregate && updatedAt > 0 && updatedAt !== flashedFor && Date.now() - updatedAt < 1000) {
            flashedFor = updatedAt
            flash()
        }
    }
    onUpdatedChanged: maybeFlash()
    Component.onCompleted: maybeFlash()
    // Words added to the editor's accessible description.
    property string extraDescription: ""
    // Room to the cell's left up to the name's x, to its right up to the
    // row's last column edge, and the room a folded summary may take to the
    // left (up to the name's text end + the column gap). All 0 by default.
    // captionRoom -1: line 2 is its owner's to show, and is not shown here.
    property real captionRoom: 0
    property real captionRightRoom: 0
    property real restRoom: 0

    // Numbers and true/false stand right, as the Device tree's do; so does a
    // word with its code.
    readonly property bool numeric: valueWord.length > 0
        || /^(?:[usi](?:8|16|32|64)|f(?:32|64)|u?int(?:8|16|32|64)|float(?:32|64)|bool)$/.test(typeText)
    // Every value ends there, an enum's name too: its owner's table keeps one
    // edge for the column (DE-3).
    property bool endAligned: false
    QtObject { id: edge; readonly property bool right: cell.numeric || cell.endAligned }
    readonly property bool floating: /^(?:f(?:32|64)|float(?:32|64))$/.test(typeText)
    readonly property bool choices: editorKind === "bool" || editorKind === "enum"
    readonly property bool draftMode: typeof commitText === "function"
    readonly property bool canOpen: editable && !locked && !isAggregate && (typeof setText === "function" || draftMode)
    // The editor is open.
    property bool open: false
    // The text in the editor is no value; the caption says what is.
    property bool invalid: false
    // An enum's code typed rather than chosen.
    property bool manualCode: false
    property string startText: ""
    // What the device holds of the value, as it was read last and as the editor
    // takes it, whatever the row has of an edit; "" where the owner does not say.
    // May still change.
    property string deviceText: ""
    onDeviceTextChanged: {
        if (!open || draftMode)
            return
        given.overtaken = given.typed
        if (deviceText.length > 0 && !given.edited)
            startText = deviceText
    }
    // The row has another text, and not from here. Nothing typed yet, the editor has
    // it too; else the row gets what is typed again, once its owner is done with it.
    onEditorTextChanged: {
        if (!open || draftMode || given.giving || editorText === given.last)
            return
        if (deviceText.length === 0 || !given.typed)
            startText = editorText
        if (given.typed) {
            Qt.callLater(given.again)
        } else {
            given.last = editorText
            if (!choices || manualCode) {
                input.text = editorText
                input.selectAll()
            }
        }
    }
    // Opened on a held text (draft mode): any value left in it is written,
    // the device's own too, since only a write lets go of a held text.
    property bool openedHeld: false
    property bool closing: false
    // Why the last text left was not kept (Details): "Not changed: “300” ·
    // u8 takes 0 to 255.", under the closed cell until it is opened again.
    property string refusal: ""
    // The words a draft's check gave for the text typed, and its preview.
    property string checkError: ""
    property string checkPreview: ""
    // What the cell said to a screen reader last, and how many times it
    // spoke (a refused Enter), for a host's check.
    property string lastAnnounced: ""
    property int announced: 0

    // Tab or Shift+Tab: the owner opens the next or previous cell.
    signal tabbed(bool forward)
    // The editor closed; byKey when by Enter or Escape, so the owner takes
    // the keyboard back (not when focus went elsewhere).
    signal finished(bool byKey)
    // Draft mode: text that is no value left by Tab or a click away, for the
    // owner to hold in its row with its reason ("Not written: …").
    signal textHeld(string text, string reason)

    implicitHeight: column.implicitHeight
    implicitWidth: Type.bodyPixels * 8

    // Opens the editor; false when this value cannot be edited now. A held
    // text opens as it was typed, selected.
    function begin() {
        if (!canOpen)
            return false
        startText = editorText
        given.typed = given.overtaken = false
        given.edited = deviceText.length > 0 && editorText !== deviceText
        refusal = ""
        checkError = ""
        checkPreview = ""
        takenFrom = ""
        takenText = ""
        invalid = false
        manualCode = false
        given.start()
        open = true
        const fromHeld = draftMode && heldText.length > 0 && !choices
        openedHeld = fromHeld
        input.text = fromHeld ? heldText : editorText
        if (choices) {
            choice.forceActiveFocus()
            if (listOpensOnBegin)
                choice.popup.open()
        } else {
            input.forceActiveFocus()
            input.selectAll()
            if (fromHeld)
                check(input.text)
        }
        return true
    }
    // Q2 (VL-3): a number typed with the value's declared unit after it -
    // "2500 Hz" or "2500Hz" - is the number. The exact unit only, case and
    // all, after at most one space; "2.5 kHz" is not "Hz" and stays refused
    // with the words that name the unit. The text without the unit, or ""
    // when it ends with none. check() tries the text as typed first, so a hex
    // "0x1B" keeps its B.
    function withoutUnit(text) {
        if (unit.length === 0 || isAggregate || (choices && !manualCode) || text.length <= unit.length || !text.endsWith(unit))
            return ""
        let bare = text.substring(0, text.length - unit.length)
        if (bare.endsWith(" "))
            bare = bare.substring(0, bare.length - 1)
        return /[0-9A-Fa-f.]$/.test(bare) ? bare : ""
    }
    // What somebody has typed and stands in the open cell, as a value; "" for none.
    // May still change.
    function typedText() {
        return open && given.typed && !invalid ? takenOf(input.text) : ""
    }
    // What the editor's text stands for: the number check() took from it.
    function takenOf(text) {
        return text === takenFrom ? takenText : text
    }
    // What the open editor of a live cell gave its owner. "6", "60" and "6000"
    // are values on the way to a refused "60000", and nobody's choice: the owner
    // gets back the value from before them at once, not when the cell is left,
    // since it may be scrolled away or deleted, or its owner sent, before that.
    QtObject {
        id: given
        // Somebody has typed here since the cell was opened. What stands in it is that
        // person's until it is closed, whatever the device's value does meanwhile:
        // goes past it, or through it.
        property bool typed: false
        // What the device holds has changed since then. Escape leaves that,
        property bool overtaken: false
        // but for a row that was edited before the cell was opened: that edit is the
        // person's too, and Escape puts it back.
        property bool edited: false
        // One was taken, and the value from before is not back yet: whose it
        // is and how it shows, should that come later.
        property bool standing: false
        property bool giving: false
        property string whose: ""
        // What the row had after the last text from here.
        property string last: ""
        // One was refused: the owner may hold a mark of it, and a draft it opened.
        property bool marked: false
        function start() {
            standing = marked = false
            last = cell.editorText
        }
        function give(text) {
            // Until one is taken the value may change under the editor: by a Read.
            if (!standing)
                cell.startText = cell.editorText
            giving = true
            const taken = cell.setText(text)
            giving = false
            marked = !taken
            if (taken) {
                standing = text !== cell.startText
                whose = cell.name
                last = cell.editorText
            }
            return taken
        }
        function takeBack() {
            giving = true
            if (standing || marked)
                standing = !cell.setText(cell.startText, true) && standing
            giving = marked = false
        }
        // While its device is at work the owner takes nothing, no value back
        // either: the text typed meanwhile is offered when that is over, and a
        // cell left by then takes back what it still shows. Offered again is also
        // a text that the row has no more.
        function again() {
            if (cell.locked || cell.draftMode)
                return
            if (cell.open && (cell.invalid || (typed && cell.editorText !== last)))
                cell.check(input.text)
            else if (!cell.open && standing && cell.name === whose && cell.editorText === last)
                takeBack()
        }
    }
    onLockedChanged: if (!locked) Qt.callLater(given.again)
    // The text typed against the row: a draft asks its owner, a live cell
    // writes it (a text that is no value is not taken).
    function check(text) {
        given.typed = true
        takenFrom = text
        takenText = text
        // A number past the device's range is refused here, before any
        // write: the same words in Details, the Batch and the Watchlist.
        rangeRefusal = typeof limitsCheck === "function" ? limitsCheck(text) : ""
        if (draftMode) {
            let verdict = typeof checkText === "function" ? checkText(text) : ({ ok: true })
            // No value as typed: the number before its unit, when it is one
            // or one past the range (whose words then say so).
            const bare = verdict && verdict.ok === false ? withoutUnit(text) : ""
            if (bare.length > 0) {
                const second = checkText(bare)
                const bareRefusal = typeof limitsCheck === "function" ? limitsCheck(bare) : ""
                if ((second && second.ok !== false) || bareRefusal.length > 0) {
                    verdict = second
                    takenText = bare
                    rangeRefusal = bareRefusal
                }
            }
            const typeOk = verdict && verdict.ok !== false
            invalid = text === startText ? false : !typeOk || rangeRefusal.length > 0
            checkError = !typeOk && verdict && typeof verdict.error === "string" ? verdict.error
                : rangeRefusal.length > 0 ? rangeRefusal : ""
            checkPreview = typeOk && rangeRefusal.length === 0 && verdict && typeof verdict.preview === "string" ? verdict.preview : ""
        } else if (typeof setText === "function") {
            if (text === editorText) {
                invalid = false
                given.last = editorText
                // Its owner, at work, may be about to take this very text back.
                if (locked && given.standing)
                    setText(text)
                return
            }
            let taken = rangeRefusal.length === 0 && given.give(text)
            const bare = !taken && rangeRefusal.length === 0 ? withoutUnit(text) : ""
            if (bare.length > 0) {
                rangeRefusal = typeof limitsCheck === "function" ? limitsCheck(bare) : ""
                taken = rangeRefusal.length === 0 && given.give(bare)
                if (taken || rangeRefusal.length > 0)
                    takenText = bare
            }
            invalid = !taken
            if (invalid)
                given.takeBack()
        }
    }
    // One step up (1) or down (-1) in the open text editor; false when the
    // value declares no step, so the key goes on as before.
    function stepBy(direction) {
        if (!open || typeof stepText !== "function" || (choices && !manualCode))
            return false
        const next = stepText(takenOf(input.text), direction)
        if (typeof next !== "string" || next.length === 0)
            return false
        if (next !== input.text) {
            input.text = next
            input.cursorPosition = input.text.length
            check(next)
        }
        return true
    }
    // What the editor holds now.
    function currentText() {
        return choices && !manualCode ? startText : takenOf(input.text)
    }
    // Why the text is no value, in the words line 2 shows.
    function whyInvalid() {
        return draftMode && checkError.length > 0 ? checkError : rangeRefusal.length > 0 ? rangeRefusal
            : locked && !draftMode ? qsTr("The value takes no text now.") : takesText
    }
    // "The device holds 2500 Hz", under what is typed; "" else. May still change.
    readonly property string besideWords: !open || !given.typed || !given.overtaken || deviceText.length === 0 ? ""
        : qsTr("The device holds %1").arg(unit.length > 0 ? deviceText + " " + unit : deviceText)
    // Draft mode: the text goes to the owner once, when it is a value that
    // differs from the value the cell was opened on, or any value when it
    // was opened on a held text.
    function commitDraft(text) {
        if (draftMode && (text !== startText || openedHeld))
            commitText(text)
    }
    // Draft mode: what is left by Tab or a click with text that is no value.
    function holdText(text, reason) {
        textHeld(text, reason)
    }
    function announce(words) {
        lastAnnounced = words
        ++announced
        input.Accessible.announce(words)
    }
    // Closes it, keeping what was typed when it is a value; true when it
    // closed. leaving: Tab or focus going elsewhere, which always close.
    // Otherwise (Enter) text that is no value keeps the editor open and is
    // announced, so a refused Enter changes nothing on screen.
    function keep(byKey, leaving) {
        if (!open || closing)
            return true
        // The same as the row's now, and not as some read before, is the same.
        if (!invalid)
            given.again()
        if (invalid && leaving !== true) {
            announce(whyInvalid())
            return false
        }
        closing = true
        if (invalid) {
            // Text that is no value is never dropped in silence: the
            // Watchlist holds it in its row; Details, whose value is the one
            // from before by now (check), says so, echoing the text, which is
            // nowhere else.
            if (draftMode)
                holdText(input.text, qsTr("Not written: %1").arg(whyInvalid()))
            else
                refusal = qsTr("Not changed: “%1” · %2").arg(input.text).arg(whyInvalid())
            given.takeBack()
        } else {
            given.start()
            // "Enter code..." left with nothing typed is no value to write.
            if (draftMode && !(manualCode && input.text.length === 0))
                commitDraft(currentText())
        }
        input.deselect()
        invalid = false
        manualCode = false
        open = false
        releaseFocus()
        closing = false
        finished(byKey === true)
        return true
    }
    // Closed, the editors keep no focus in their row's scope: the row's keys
    // (Esc on a held text) reach the row's owner, not a hidden editor.
    function releaseFocus() {
        input.focus = false
        choice.focus = false
    }
    // Closes it and puts back the value it had when it was opened.
    function revert() {
        if (!open || closing)
            return
        closing = true
        refusal = ""
        given.takeBack()
        input.deselect()
        invalid = false
        manualCode = false
        open = false
        releaseFocus()
        closing = false
        finished(true)
    }
    function reset() {
        given.start()
        refusal = ""
        open = false
        invalid = false
        manualCode = false
        input.focus = false
        choice.focus = false
    }
    // The exact value a float cell encodes and its bits, for the caption's tooltip.
    function exactText(text) {
        const number = Number(text)
        if (!isFinite(number) || text.length === 0)
            return ""
        const bytes = new DataView(new ArrayBuffer(8))
        const hex = function(value) { return value.toString(16).toUpperCase().padStart(8, "0") }
        if (/^(?:f32|float32)$/.test(typeText)) {
            const single = Math.fround(number)
            bytes.setFloat32(0, single)
            return String(single) + " · 0x" + hex(bytes.getUint32(0))
        }
        bytes.setFloat64(0, number)
        return String(number) + " · 0x" + hex(bytes.getUint32(0)) + hex(bytes.getUint32(4))
    }
    // The folded summary that fits `room` characters: whole parts only, then
    // the tail ("…}" or "… 64 items]"); "{…}" / "[… N items]" when none fits.
    function summaryFor(room) {
        return brief.of(room, summaryRounded && summaryRounded.length > 0 ? summaryRounded : summaryParts || [])
    }
    // Everything the model gave, up to its eight parts and every digit of them, for the tooltip.
    function summaryAll() {
        return brief.of(1e9, summaryParts || [])
    }
    QtObject {
        id: brief
        function of(room, parts) {
            const count = function(n) { return n === 1 ? qsTr("1 item") : qsTr("%L1 items").arg(n) }
            const total = cell.itemCount >= 0 ? cell.itemCount : cell.childCount
            if (cell.summaryKind === "arrayOfAggregates")
                return "[" + count(total) + "]"
            const isStruct = cell.summaryKind === "struct"
            const open = isStruct ? "{" : "[", close = isStruct ? "}" : "]"
            const tail = isStruct ? "…" : "… " + count(total)
            const complete = parts.length >= total
            if (complete) {
                const whole = open + parts.join(", ") + close
                if (whole.length <= room)
                    return whole
            }
            for (let k = complete ? parts.length - 1 : parts.length; k >= 1; --k) {
                const text = open + parts.slice(0, k).join(", ") + ", " + tail + close
                if (text.length <= room)
                    return text
            }
            return open + tail + close
        }
    }

    // A choice's words with its code beside the name, so the constant
    // written is in sight: "false (0)", "Idle (0)", "Idle (0x00)" in hex. A
    // negative code in hex is its bits at the type's width, "Off (0xFF)".
    function codeLabel(item) {
        let label = item.label
        if (editorKind === "bool" && !/\(\d+\)$/.test(label))
            label = item.text + (item.text === "true" ? " (1)" : " (0)")
        if (!hexCodes)
            return label
        const found = /^(.*) \((-?\d+)\)$/.exec(label)
        if (!found)
            return label
        const bits = /(?:8|16|32|64)/.exec(typeText)
        const digits = (bits ? Number(bits[0]) : 8) / 4
        const code = Number(found[2])
        if (code >= 0)
            return found[1] + " (0x" + code.toString(16).toUpperCase().padStart(digits, "0") + ")"
        // Two's complement at the width: every digit of |code| - 1 turned.
        const turned = (-code - 1).toString(16).padStart(digits, "0").split("")
                       .map(function(digit) { return (15 - parseInt(digit, 16)).toString(16) }).join("")
        return found[1] + " (0x" + turned.toUpperCase() + ")"
    }
    readonly property var options: {
        const rows = []
        for (let i = 0; i < editorChoices.length; ++i) {
            const item = editorChoices[i]
            if (item && typeof item.label === "string" && typeof item.text === "string")
                rows.push({ label: codeLabel(item), text: item.text, manual: false,
                            isDefault: cell.defaultText.length > 0 && item.text === cell.defaultText })
        }
        if (editorKind === "enum" && !rows.some(function(item) { return item.text === cell.editorText }))
            rows.unshift({ label: (choicesTruncated ? qsTr("Code (%1)") : qsTr("Unknown (%1)")).arg(editorText),
                           text: editorText, manual: false })
        if (editorKind === "enum")
            rows.push({ label: qsTr("Enter code…"), text: "", manual: true })
        return rows
    }
    readonly property int optionIndex: {
        for (let i = 0; i < options.length; ++i)
            if (!options[i].manual && options[i].text === editorText)
                return i
        return -1
    }

    ColumnLayout {
        id: column
        width: parent.width
        spacing: Type.tight

        Item {
            id: line
            Layout.fillWidth: true
            Layout.rightMargin: cell.unitSlot
            implicitHeight: Type.rowHeight
            // The unit, left-aligned in its slot after the value; never cut
            // short of its slot, elided past it, whole in the tooltip.
            Text {
                id: unitLabel
                objectName: "valueUnit"
                // Beside a value and beside the dash of one not read (DE-2): a
                // reading changes the dash only. Never beside a held text; the
                // slot keeps its width, so nothing moves.
                visible: cell.unitSlot > 0 && (cell.open || cell.pending || !cell.held)
                x: parent.width + Type.groupSpacing
                width: cell.unitWidth
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: cell.unit
                elide: Text.ElideRight
                font.family: Type.fixedFamily
                color: cell.highlighted ? Theme.selectedForeground : Theme.textSecondary
                Accessible.ignored: true
                HoverHandler { id: unitHover }
                PlainToolTip {
                    visible: unitHover.hovered && unitLabel.truncated
                    text: cell.unit
                }
                TextMetrics { id: unitMetrics; font: unitLabel.font; text: cell.unit }
            }

            HoverHandler { id: hover; enabled: cell.canOpen && !cell.open && cell.openOnClick }
            TapHandler {
                enabled: cell.canOpen && !cell.open && cell.openOnClick
                onTapped: cell.begin()
            }
            // A cell that opens on a click says so under the pointer.
            Rectangle {
                anchors.fill: parent
                visible: hover.hovered && !cell.highlighted
                color: Theme.stateHover
                Accessible.ignored: true
            }
            // A value that changed with the action just ended: the accent,
            // fading out once.
            Rectangle {
                id: flashFill
                objectName: "valueFlash"
                anchors.fill: parent
                radius: Type.radius
                color: Theme.accent
                opacity: 0
                Accessible.ignored: true
                OpacityAnimator {
                    id: flashAnimation
                    target: flashFill
                    from: 0.4
                    to: 0
                    duration: 400 // Motion.flash
                    easing.type: Easing.OutQuad
                }
            }
            Label {
                id: shown
                objectName: "valueText"
                property string scalarName: cell.name
                visible: !cell.open && !cell.isAggregate && !cell.held && !cell.pending && cell.valueWord.length === 0
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                // An enum reads its name with the code, as its list does.
                text: cell.editorKind === "enum" && cell.optionIndex >= 0 && !cell.isAggregate
                      ? cell.options[cell.optionIndex].label : cell.rounded.length > 0 ? cell.rounded : cell.value
                color: cell.highlighted ? Theme.selectedForeground
                    : cell.stale || cell.noValue ? Theme.textMuted : cell.outOfRange ? Theme.warning
                    : cell.changed ? Theme.info : Theme.textPrimary
                font.family: Type.fixedFamily
                font.italic: cell.stale
                horizontalAlignment: edge.right ? Text.AlignRight : Text.AlignLeft
                // The dash is said in words, with the unit it will be read in.
                Accessible.name: cell.noValue ? (cell.unit.length > 0 ? qsTr("not read, unit %1").arg(cell.unit) : qsTr("not read"))
                    : cell.unit.length > 0 ? qsTr("%1 %2").arg(text).arg(cell.unit) : text
                Accessible.description: [cell.stale ? qsTr("From an earlier run; the values have changed since.") : "",
                                         cell.rounded.length > 0 ? cell.value : "",
                                         cell.outOfRange ? cell.beyondWords : "", cell.limitsHint]
                    .filter(function(part) { return part.length > 0 }).join(" ")
                HoverHandler { id: shownHover }
                // The closed cell tells what the device declares (VL-3a): the
                // value whole when cut or rounded, the stale note, a reading past its
                // range, and the range line - without opening an editor.
                PlainToolTip {
                    objectName: "valueToolTip"
                    readonly property string words: [
                        shown.truncated || cell.rounded.length > 0 ? (cell.unit.length > 0 ? qsTr("%1 %2").arg(cell.value).arg(cell.unit) : cell.value) : "",
                        cell.stale && cell.staleNote.length > 0 ? cell.staleNote : "",
                        cell.outOfRange ? cell.beyondWords : "",
                        cell.limitsHint].filter(function(part) { return part.length > 0 }).join("\n")
                    visible: shownHover.hovered && words.length > 0
                    text: words
                }
                TextMetrics { id: shownMetrics; font: shown.font; text: shown.text }
            }
            // A bool's or an enum's word with its code (WL-9 B2): one row
            // right-aligned on the value's edge; the word elides, the code
            // never.
            Row {
                id: twoTone
                objectName: "valueTwoTone"
                visible: !cell.open && !cell.isAggregate && !cell.held && !cell.pending && cell.valueWord.length > 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    id: wordText
                    objectName: "valueWordText"
                    width: Math.max(0, Math.min(implicitWidth, line.width - codeText.implicitWidth))
                    textFormat: Text.PlainText
                    text: cell.valueWord
                    elide: Text.ElideRight
                    font.family: Type.fixedFamily
                    font.italic: cell.stale
                    color: cell.highlighted ? Theme.selectedForeground
                         : cell.stale ? Theme.textMuted : cell.changed ? Theme.info : Theme.textPrimary
                }
                Text {
                    id: codeText
                    objectName: "valueCodeText"
                    visible: cell.valueCode.length > 0
                    textFormat: Text.PlainText
                    text: " (" + cell.valueCode + ")"
                    font.family: Type.fixedFamily
                    font.italic: cell.stale
                    color: cell.highlighted ? Theme.selectedForeground
                         : cell.stale ? Theme.textMuted : cell.changed ? Theme.info : Theme.textSecondary
                }
            }
            // A held text (WL-9 C4): the error glyph, then the text struck
            // through, right-aligned on the value's edge; it may grow left over
            // the owner's room as the editor does, and elides in its middle
            // past that. Never measured into the column.
            Row {
                id: heldRow
                objectName: "valueHeld"
                visible: !cell.open && cell.held
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Type.spacing
                // The whole text when it is cut, then the way back.
                HoverHandler { id: heldHover }
                PlainToolTip {
                    objectName: "valueHeldToolTip"
                    delay: 700
                    readonly property string tip: [heldLabel.truncated ? cell.heldText : "", cell.heldHint]
                        .filter(function(part) { return part.length > 0 }).join(" · ")
                    visible: heldHover.hovered && tip.length > 0
                    text: tip
                }
                ErrorGlyph {
                    id: heldGlyph
                    objectName: "valueHeldGlyph"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    id: heldLabel
                    objectName: "valueHeldText"
                    readonly property real room: cell.width + Math.max(0, cell.editorRoom) - heldGlyph.width - heldRow.spacing
                    width: Math.max(0, Math.min(implicitWidth, room))
                    textFormat: Text.PlainText
                    text: cell.heldText
                    elide: Text.ElideMiddle
                    font.family: Type.fixedFamily
                    font.strikeout: true
                    // The error colour stays on a selection (4.53:1).
                    color: Theme.error
                }
            }
            // A write under way: what was typed, quiet, until the outcome.
            Label {
                id: pendingLabel
                objectName: "valuePending"
                visible: !cell.open && !cell.isAggregate && cell.pending
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: cell.pendingText
                font.family: Type.fixedFamily
                color: cell.highlighted ? Theme.selectedForeground : Theme.textSecondary
                horizontalAlignment: edge.right ? Text.AlignRight : Text.AlignLeft
            }
            // Past 400 ms a 2 px line along the bottom of the value's line;
            // with reduced motion a still one.
            ProgressLine {
                objectName: "valueProgress"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                thickness: 2
                visible: !cell.open && cell.pending
                running: cell.pending
                reducedMotion: cell.reducedMotion
                description: qsTr("Writing %1").arg(cell.name)
            }
            // A folded branch: its members' values, right-aligned to the
            // Value column's edge and reaching left over the Name's spare
            // room. Never part of the column's measured width.
            Label {
                id: summary
                objectName: "foldedSummary"
                visible: cell.isAggregate && !cell.expanded && !cell.open
                x: -cell.restRoom
                width: parent.width + cell.restRoom
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignRight
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.family: Type.fixedFamily
                font.italic: cell.stale
                color: cell.highlighted ? Theme.selectedForeground
                    : cell.stale || text === "–" ? Theme.textMuted : Theme.textSecondary
                readonly property real advance: summaryMetrics.advanceWidth
                text: cell.summaryKind.length === 0 ? (cell.value.length > 0 ? cell.value : "–")
                    : cell.summaryFor(advance > 0 ? Math.floor(width / advance) : 0)
                Accessible.ignored: true
                HoverHandler { id: summaryHover }
                PlainToolTip {
                    objectName: "foldedSummaryToolTip"
                    delay: 700
                    visible: summaryHover.hovered && cell.summaryKind.length > 0 && summary.text !== cell.summaryAll()
                    text: cell.summaryAll()
                }
                TextMetrics { id: summaryMetrics; font: summary.font; text: "0" }
            }
            // The pencil sits in the gap after the value, so digits never move.
            Shape {
                id: pencil
                objectName: "valueEditGlyph"
                // On a 12-unit grid, scaled to the glyph.
                readonly property real s: width / 12
                visible: hover.hovered
                x: parent.width + cell.unitSlot + Math.max(0, (Type.padding * 2 - width) / 2)
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(Type.bodyPixels * 0.9)
                height: width
                preferredRendererType: Shape.CurveRenderer
                Accessible.ignored: true
                // A pencil from the lower left to the upper right.
                ShapePath {
                    strokeColor: Theme.textSecondary
                    strokeWidth: Math.max(1, pencil.s * 1.1)
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    capStyle: ShapePath.RoundCap
                    startX: pencil.s * 1.5
                    startY: pencil.s * 10.5
                    PathLine { x: pencil.s * 2.3; y: pencil.s * 7.6 }
                    PathLine { x: pencil.s * 8.4; y: pencil.s * 1.5 }
                    PathLine { x: pencil.s * 10.5; y: pencil.s * 3.6 }
                    PathLine { x: pencil.s * 4.4; y: pencil.s * 9.7 }
                    PathLine { x: pencil.s * 1.5; y: pencil.s * 10.5 }
                    PathMove { x: pencil.s * 7.0; y: pencil.s * 2.9 }
                    PathLine { x: pencil.s * 9.1; y: pencil.s * 5.0 }
                }
            }
            Basic.TextField {
                id: input
                objectName: "scalarEditor"
                property string scalarName: cell.name
                visible: cell.open && (!cell.choices || cell.manualCode)
                // Its whole text and the cursor wide, growing leftwards over the
                // owner's room; never narrower than the cell.
                readonly property real needed: Math.ceil(inputMetrics.advanceWidth) + leftPadding + rightPadding + 3
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: Math.max(parent.width, Math.min(parent.width + Math.max(0, cell.editorRoom), needed))
                // Grown to fit, the text shows from its start.
                onWidthChanged: if (needed <= width) ensureVisible(0)
                leftPadding: Type.tight + 1
                rightPadding: Type.tight + 1
                topPadding: 0
                bottomPadding: 0
                verticalAlignment: TextInput.AlignVCenter
                horizontalAlignment: edge.right || cell.manualCode ? TextInput.AlignRight : TextInput.AlignLeft
                font.family: Type.fixedFamily
                color: Theme.textPrimary
                selectByMouse: true
                placeholderText: cell.manualCode ? qsTr("Numeric code") : ""
                placeholderTextColor: Theme.textMuted
                // Text that is no value: the border in the error colour while
                // it is typed, so a refused Enter changes nothing on screen.
                background: Rectangle {
                    objectName: "scalarEditorBorder"
                    color: Theme.surfaceWindow
                    border.width: 1
                    border.color: cell.invalid ? Theme.error : input.activeFocus ? Theme.focusRing : Theme.outline
                    radius: Type.radius
                }
                Accessible.name: qsTr("Value for %1").arg(cell.name)
                Accessible.description: [cell.steps && cell.stepWords.length > 0
                                             ? qsTr("Up and Down change it by %1.").arg(cell.stepWords) : "",
                                         cell.invalid ? cell.whyInvalid() : [cell.limitsHint, cell.detail]
                                             .filter(function(part) { return part.length > 0 }).join(". "),
                                         cell.besideWords.length > 0 ? cell.besideWords + "." : "",
                                         captionBox.closedWords.length > 0 ? "" : caption.truncated ? captionBox.words : "",
                                         cell.extraDescription].filter(function(part) { return part.length > 0 }).join(" ")
                // The same text as the row's writes nothing (no step to undo).
                onTextEdited: cell.check(text)
                TextMetrics {
                    id: inputMetrics
                    font: input.font
                    text: input.text.length > 0 ? input.text : input.placeholderText
                }
                // A TextField hands Enter on to its parents after `accepted`,
                // and the table behind it opened the cell again with all its
                // text selected. Enter is taken here: it keeps and closes, and
                // only Ctrl+Enter goes on (to Apply, Execute or Call) - never
                // when the text is no value, which keeps the editor open.
                Keys.onReturnPressed: function(event) {
                    event.accepted = !cell.keep(true) || !(event.modifiers & Qt.ControlModifier)
                }
                Keys.onEnterPressed: function(event) {
                    event.accepted = !cell.keep(true) || !(event.modifiers & Qt.ControlModifier)
                }
                Keys.onEscapePressed: function(event) { event.accepted = cell.open; cell.revert() }
                Keys.onTabPressed: function(event) { cell.keep(false, true); cell.tabbed(true); event.accepted = true }
                Keys.onBacktabPressed: function(event) { cell.keep(false, true); cell.tabbed(false); event.accepted = true }
                // The open editor keeps the keys (VL-3d): Up and Down step by
                // the device's step and do nothing without one, Page Up and
                // Page Down ten steps - the table never moves under it.
                Keys.onUpPressed: function(event) { cell.stepBy(1); event.accepted = true }
                Keys.onDownPressed: function(event) { cell.stepBy(-1); event.accepted = true }
                Keys.onPressed: function(event) {
                    if (event.key !== Qt.Key_PageUp && event.key !== Qt.Key_PageDown)
                        return
                    const direction = event.key === Qt.Key_PageUp ? 1 : -1
                    for (let i = 0; i < 10 && cell.stepBy(direction); ++i) {}
                    event.accepted = true
                }
                onActiveFocusChanged: if (!activeFocus && visible) cell.keep(false, true)
                // The wheel steps only the editor that has the focus, and only
                // a value with a step: elsewhere it scrolls the table.
                WheelHandler {
                    objectName: "scalarEditorWheel"
                    enabled: input.activeFocus && cell.steps
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    property real pending: 0
                    onWheel: function(event) {
                        pending += event.angleDelta.y
                        while (Math.abs(pending) >= 120) {
                            const direction = pending > 0 ? 1 : -1
                            pending -= direction * 120
                            if (!cell.stepBy(direction)) {
                                pending = 0
                                break
                            }
                        }
                    }
                }
            }
            ComboBox {
                id: choice
                objectName: "valueChoice"
                visible: cell.open && cell.choices && !cell.manualCode
                height: parent.height
                // As wide as its widest choice with the arrow, "false (0)" or
                // "Active (0x02)" never cut: growing leftwards over the owner's
                // room as the text editor does, the right edge on the cell's.
                readonly property real widestChoice: {
                    let widest = 0
                    for (let i = 0; i < cell.options.length; ++i)
                        widest = Math.max(widest, choiceMetrics.advanceWidth(cell.options[i].label)
                                          + (cell.options[i].isDefault === true
                                             ? Type.groupSpacing + defaultMetrics.advanceWidth(qsTr("default")) : 0))
                    return Math.ceil(widest)
                }
                FontMetrics { id: defaultMetrics; font.pointSize: Type.caption }
                readonly property real needed: Math.max(implicitWidth, widestChoice + leftPadding + rightPadding + 2
                    + (contentItem && typeof contentItem.leftPadding === "number"
                       ? contentItem.leftPadding + contentItem.rightPadding : 0))
                width: Math.min(parent.width + Math.max(0, cell.editorRoom), needed)
                x: edge.right || width > parent.width ? parent.width - width : 0
                implicitContentWidthPolicy: ComboBox.WidestText
                // The list never cuts a choice either: as wide as the widest in
                // the current one's weight, its right edge on the box's.
                popup.width: Math.max(width, widestChoice + choiceProbe.leftPadding + choiceProbe.rightPadding
                                             + popup.leftPadding + popup.rightPadding + 2)
                popup.x: width - popup.width
                // The list's row as a style draws it, the current one in bold:
                // its padding and its font measure every choice.
                ItemDelegate {
                    id: choiceProbe
                    visible: false
                    font.weight: Font.DemiBold
                    Accessible.ignored: true
                }
                FontMetrics {
                    id: choiceMetrics
                    font: choiceProbe.font
                }
                topPadding: 0
                bottomPadding: 0
                palette.light: Theme.stateSelected
                palette.midlight: Theme.stateHover
                palette.mid: Theme.buttonFillPressed
                palette.dark: Theme.textSecondary
                palette.text: Theme.textPrimary
                palette.buttonText: Theme.textPrimary
                palette.highlight: Theme.stateSelected
                palette.highlightedText: Theme.selectedForeground
                textRole: "label"
                valueRole: "text"
                model: cell.options
                currentIndex: cell.optionIndex
                // The bar of an open list goes with the value until somebody moves
                // it: what it stands on is what Enter takes.
                QtObject {
                    id: bar
                    property bool moved: false
                    property bool follows: false
                    function follow() {
                        if (cell.draftMode || moved || !choice.popup.visible)
                            return
                        follows = true
                        for (let i = choice.count; i > 0 && choice.highlightedIndex !== choice.currentIndex; --i) {
                            if (choice.highlightedIndex < choice.currentIndex)
                                choice.incrementCurrentIndex()
                            else
                                choice.decrementCurrentIndex()
                        }
                        follows = false
                    }
                }
                onHighlightedIndexChanged: {
                    if (popup.visible && !bar.follows && highlightedIndex >= 0 && highlightedIndex !== currentIndex)
                        bar.moved = true
                }
                onCurrentIndexChanged: bar.follow()
                // A code without a name has a row of its own, and comes and goes.
                onModelChanged: Qt.callLater(bar.follow)
                popup.onAboutToShow: bar.moved = false
                // A choice, the current one in bold; the device's default says
                // so at its right in the secondary ink, and in its spoken name.
                delegate: ItemDelegate {
                    id: choiceRow
                    required property var modelData
                    required property int index
                    objectName: "valueChoiceItem"
                    width: ListView.view ? ListView.view.width : implicitWidth
                    highlighted: choice.highlightedIndex === index
                    font.weight: choice.currentIndex === index ? Font.DemiBold : Font.Normal
                    contentItem: RowLayout {
                        spacing: Type.groupSpacing
                        Text {
                            Layout.fillWidth: true
                            text: choiceRow.modelData.label
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font: choiceRow.font
                            color: choiceRow.highlighted ? Theme.selectedForeground : Theme.textPrimary
                        }
                        Text {
                            objectName: "valueChoiceDefault"
                            visible: choiceRow.modelData.isDefault === true
                            text: qsTr("default")
                            textFormat: Text.PlainText
                            font.pointSize: Type.caption
                            color: choiceRow.highlighted ? Theme.selectedForeground : Theme.textSecondary
                        }
                    }
                    Accessible.name: choiceRow.modelData.isDefault === true
                                     ? qsTr("%1, default").arg(choiceRow.modelData.label) : choiceRow.modelData.label
                }
                Accessible.name: qsTr("Value for %1").arg(cell.name)
                Accessible.description: [cell.choicesTruncated
                    ? qsTr("The list is limited. Choose Enter code to use another numeric code.") : cell.detail,
                    cell.extraDescription].filter(function(part) { return part.length > 0 }).join(" ")
                onActivated: function(index) {
                    const item = cell.options[index]
                    if (!item)
                        return
                    // The box shows the cell's value again, not the entry just picked.
                    currentIndex = Qt.binding(function() { return cell.optionIndex })
                    if (item.manual) {
                        cell.manualCode = true
                        input.text = ""
                        input.forceActiveFocus()
                        return
                    }
                    if (cell.draftMode) {
                        cell.commitDraft(item.text)
                    } else if (typeof cell.setText === "function") {
                        cell.invalid = !given.give(item.text)
                        if (cell.invalid)
                            given.takeBack()
                    }
                    currentIndex = Qt.binding(function() { return cell.optionIndex })
                    cell.keep(true, true)
                }
                Keys.onEscapePressed: function(event) { event.accepted = cell.open; cell.revert() }
                Keys.onTabPressed: function(event) { cell.keep(false, true); cell.tabbed(true); event.accepted = true }
                Keys.onBacktabPressed: function(event) { cell.keep(false, true); cell.tabbed(false); event.accepted = true }
                // Closed without a choice: the value stays as it was.
                popup.onClosed: popupClosed.restart()
                Timer {
                    id: popupClosed
                    interval: 0
                    onTriggered: if (cell.open && cell.choices && !cell.manualCode) cell.keep(false, true)
                }
                onActiveFocusChanged: if (!activeFocus && visible && !popup.visible) cell.keep(false, true)
            }
        }
        // Line 2, one quiet line whole (WL-9 C3): what a float encodes, a
        // preview, the owner's note, the words for text that is no value, a
        // held text's reason, or a note under the closed cell. Its height is
        // its laid-out text, with `spacing` below, so the row's focus frame
        // never covers it. One line right-aligned on the value's edge when it
        // fits left of it to the name; else on the column group's edge, or
        // from the name's x where the group runs far past the value (DE-3);
        // else wrapped from the name's x, up to three lines, then cut, the
        // whole in its tooltip and the editor's description.
        Item {
            id: captionBox
            objectName: "valueCaptionBox"
            readonly property bool encoded: cell.open && !cell.invalid && !cell.draftMode && cell.floating
                && cell.canonicalText.length > 0 && input.text.length > 0 && input.text !== cell.canonicalText
            readonly property bool refused: !cell.open && cell.refusal.length > 0
            // Under the closed cell: a held text's reason, Details' "Not
            // changed", or its note.
            readonly property string closedWords: cell.open || cell.pending ? ""
                : cell.held ? cell.heldReason : cell.refusal.length > 0 ? cell.refusal
                : cell.outOfRange && cell.beyondWords.length > 0 ? cell.beyondWords : cell.standingNote
            readonly property bool isError: cell.open ? cell.invalid : (cell.held || refused)
            // A value the device reported beyond its range: the warning
            // colour and its glyph, never colour alone.
            readonly property bool warns: !cell.open && !cell.pending && !cell.held && !refused
                && cell.outOfRange && cell.beyondWords.length > 0
            readonly property real glyphSpace: warns ? beyondGlyph.width + Type.spacing : 0
            readonly property string words: {
                if (cell.open) {
                    const parts = cell.besideWords.length > 0 ? [cell.besideWords] : []
                    if (cell.invalid)
                        return [cell.whyInvalid()].concat(parts).join(" · ")
                    if (cell.limitsHint.length > 0)
                        parts.push(cell.limitsHint)
                    if (encoded)
                        parts.push(qsTr("Encoded: %1 (%2)").arg(cell.canonicalText).arg(cell.typeText))
                    if (cell.draftMode && cell.checkPreview.length > 0)
                        parts.push(cell.checkPreview.charAt(0) === "=" ? cell.checkPreview : "= " + cell.checkPreview)
                    if (cell.note.length > 0)
                        parts.push(cell.note)
                    return parts.join(" · ")
                }
                return closedWords
            }
            visible: words.length > 0 && cell.captionRoom >= 0
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Math.ceil(caption.contentHeight) : 0
            Layout.bottomMargin: visible ? Type.spacing : 0
            Label {
                id: caption
                objectName: "valueCaption"
                readonly property real natural: Math.ceil(captionMetrics.advanceWidth) + 1 + captionBox.glyphSpace
                readonly property real nearRoom: cell.width + cell.captionRoom
                readonly property real allRoom: nearRoom + cell.captionRightRoom
                readonly property bool nearFits: natural <= nearRoom
                readonly property bool wraps: natural > allRoom
                x: -cell.captionRoom
                width: nearFits ? nearRoom : cell.endAligned ? Math.min(natural, allRoom) : allRoom
                textFormat: Text.PlainText
                wrapMode: wraps ? Text.Wrap : Text.NoWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.pointSize: Type.caption
                horizontalAlignment: wraps ? Text.AlignLeft : Text.AlignRight
                leftPadding: wraps ? captionBox.glyphSpace : 0
                // Errors and held reasons keep the error colour on a selection;
                // the warning gives way to the selected foreground (3.6:1).
                color: captionBox.isError ? Theme.error : cell.highlighted ? Theme.selectedForeground
                    : captionBox.warns ? Theme.warning : Theme.textSecondary
                text: captionBox.words
                Accessible.ignored: true
                HoverHandler { id: captionHover }
                PlainToolTip {
                    objectName: "valueCaptionToolTip"
                    delay: 700
                    readonly property string tip: cell.open && cell.note.length > 0 && cell.noteDetail.length > 0 && !captionBox.isError
                        ? cell.noteDetail
                        : captionBox.encoded ? cell.exactText(cell.canonicalText)
                        : caption.truncated ? captionBox.words : ""
                    visible: captionHover.hovered && tip.length > 0
                    text: tip
                }
                TextMetrics { id: captionMetrics; font: caption.font; text: captionBox.words }
            }
            ErrorGlyph {
                id: beyondGlyph
                objectName: "valueBeyondGlyph"
                visible: captionBox.warns
                color: cell.highlighted ? Theme.selectedForeground : Theme.warning
                x: caption.wraps ? caption.x : caption.x + caption.width - caption.contentWidth - captionBox.glyphSpace
                y: Math.max(0, (Math.min(caption.contentHeight, captionMetrics.height) - height) / 2)
            }
        }
        Button {
            visible: cell.isAggregate && cell.expanded && cell.childCount > 128
            enabled: cell.loadedCount < cell.childCount
            text: qsTr("Load next 128 · %1/%2").arg(cell.loadedCount).arg(cell.childCount)
            onClicked: if (typeof cell.loadMore === "function") cell.loadMore()
        }
    }
}
