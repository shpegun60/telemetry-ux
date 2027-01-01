// The one "+" row for every target (WL-10b): the Watchlist's "+ Add a path",
// the Batch's "+ Add a Field, Command or Service" and the Plot's "+ Value"
// are this row with an adapter of their own - its rest text, its target (the
// mask: what PathCompletion lists), its add and its words. One behaviour for
// all three.
//
// At rest it is "+ <restText>"; a click, Insert or Down from the last row
// edits it. Typing lists, 80 ms after the last key: an empty field or one
// ending at a separator lists that level, groups first, then Fields,
// Commands, Services; anything else finds as the Device tree does. The best
// match is highlighted only while the text names nothing whole, so
// "control/" + Enter adds all of control. Tab (or Right at the end) writes
// the highlighted path, or the common start, one segment - "power/",
// "device/Config.", "signals/Samples[" - and lists its children; with
// nothing to complete it leaves the field. Enter adds the highlighted row,
// else what the text names. Ctrl+Backspace goes up one segment; Esc closes
// the list, then empties the field. A click away keeps the text and never
// adds. A pasted line that names one thing, or several lines, add at once.
// The line under the field says what Enter would do, with counts by kind,
// before Enter; a refusal in words with the glyph. Presentation only: the
// adapter's provider resolves and adds. MIT.
//
// The adapter: add(lines) -> {notice, undoable, serial, clear, refused,
// calls, allow, reads} (serial: the step the addition recorded, 0 when
// none); reveal(check) for a value already watched; ctrlEnter(check) ->
// true when it handled Ctrl+Enter (the Plot's new Plot).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: addRow
    required property var adapter
    // The provider: a PathCompletionSource (the Dynamic provider); a host's
    // own lists nothing.
    property var provider: null
    // What completes the typed text, a PathCompletionSource, and what says
    // whether changes are allowed and tells that something moved, a
    // PanelFacet: each is the provider unless a typed row (WatchAddRow) gives
    // its own facet, which is both.
    property var completionSource: provider
    property var facet: provider

    // Where the typed text is checked when nothing lists and checks it (no
    // provider, or one that is no PathCompletionSource): an object with
    // checkPath(text), the answer {status ("adds" to be added), words or
    // message}. Null: the provider's completion alone.
    property var checker: null
    function checked(text) {
        const listed = completion.check(text)
        if (!checker || listed.status !== "empty" || text.trim().length === 0)
            return listed
        const said = checker.checkPath(text) || ({})
        return Object.assign({}, said, {
            enter: said.enter !== undefined ? said.enter : said.status === "adds" ? "add" : "",
            words: said.words !== undefined ? said.words : (said.message || "")
        })
    }
    property int target: PathCompletion.Watchlist
    // The children's objectNames: prefix + "Rest", "Field", "Popup",
    // "Candidates", "Candidate", "Check".
    property string namePrefix: "pathAdd"
    property string restText: qsTr("Add a path")
    property string placeholderText: ""
    property string accessibleName: ""
    property string accessibleDescription: ""
    // The list's widest: it keeps 46 × the body size in a wide panel.
    property real popupMaxWidth: Type.bodyPixels * 46
    // The Plot's curve colours, by palette place, for its notes and check line.
    property var curveColors: []
    // Where the "+" stands and how wide its column is, and where the words
    // and the field start: by default the "+" in one indent step, the words
    // after it. A list with columns (the Batch's) puts the "+" in its
    // number column and the words under its first text column.
    property real plusX: Type.padding
    property real plusWidth: Type.indent
    property int plusAlignment: Text.AlignHCenter
    property real textX: plusX + plusWidth + Type.tight
    // What the host keeps right under the row (the Plot's "Plot in a new Plot"):
    // the list opens below it, or it would cover it.
    property real heldBelow: 0
    onHeldBelowChanged: if (popup.visible) popup.place()
    // Words the adapter adds at the end of the check line.
    property string checkTail: ""
    // A refusal said while the field is still empty ("This Plot is full").
    property string idleWords: ""
    // The landing slot (DD-1): while a drag hovers the target, this row is
    // where things land - same place, same height, so nothing moves. It says
    // where ("items 3-29", "at the end") and how many by kind; the parts
    // that act stand out with their glyph. A refusal says why, with the
    // glyph, in the error colour. The content rises in and fades out;
    // reduced motion shows it at once.
    property bool landing: false
    property string landingWhere: ""
    // [{text, kind: "" | "command" | "service"}]: the counts by kind.
    property var landingParts: []
    property string landingRefusal: ""
    // The whole sentence, for a screen reader and the tooltip.
    property string landingDetail: ""
    property bool reducedMotion: Motion.reduced
    readonly property bool landingRefused: landingRefusal.length > 0
    // Shown while landing, and while it fades after.
    readonly property bool landingShown: landing || slotLeave.running
    // The slot's content is moving (for checks: never with reduced motion).
    readonly property bool landingMoving: slotEnter.running || slotLeave.running
    onLandingChanged: {
        if (landing) {
            slotLeave.stop()
            if (reducedMotion) {
                slot.y = 0
                slot.opacity = 1
            } else {
                slotEnter.restart()
            }
        } else if (!reducedMotion) {
            slotEnter.stop()
            slotLeave.restart()
        }
    }
    // "items 3-29: 23 reads": where, then the quiet parts; the parts that act
    // follow with their glyphs.
    function slotWords(where, parts) {
        const quiet = (parts || []).filter(part => part.kind !== "command" && part.kind !== "service")
                                   .map(part => part.text).join(" · ")
        if (where.length > 0 && quiet.length > 0)
            return qsTr("%1: %2").arg(where).arg(quiet)
        return where.length > 0 ? where : quiet
    }
    // Says what an addition did, on the panel's notice line, and the step it
    // recorded (UR-1), 0 when none; result is the adapter's whole answer.
    signal added(string notice, bool undoable, int serial)
    signal addedWith(var result)
    // Up from the field: back to the rows.
    signal leaveUp()
    property bool editing: false
    // While editing the field is the Tab stop, not the row. The row stays one
    // until the field has the keys: Qt refuses (and warns) to drop the flag
    // from the item that has the active focus, as the row does when Tab
    // reaches it and begin() starts the edit.
    activeFocusOnTab: !editing || (activeFocus && !field.activeFocus)
    onActiveFocusChanged: if (activeFocus && !editing) begin()
    readonly property alias text: field.text
    readonly property alias completion: completion
    // The row the keys are on, -1 for the text; moved by the keys or the
    // pointer (pickedByKeys) it stays until the text changes.
    property int highlighted: -1
    property bool pickedByKeys: false
    // The list was shut by Esc: it opens again with the next key.
    property bool listShut: false
    // What Enter would do, for the line under the field.
    property var check: ({ status: "empty", words: "" })
    // The type column of the list: as wide as the widest type seen, growing only.
    property real typeColumn: 0
    property real noteColumn: 0
    implicitHeight: column.implicitHeight
    implicitWidth: column.implicitWidth

    PathCompletion {
        id: completion
        objectName: addRow.namePrefix + "Completion"
        source: addRow.completionSource
        target: addRow.target
        onListed: {
            // Listed again for the same text (the notes changed): a row the
            // keys moved to stays.
            if (addRow.keepPick && addRow.highlighted < completion.total) {
                addRow.keepPick = false
            } else {
                addRow.keepPick = false
                addRow.pickedByKeys = false
                addRow.highlighted = completion.best
            }
            addRow.recheck()
            addRow.place()
        }
    }
    // The text the rows are for: set a moment after the last key.
    Timer { id: settleTimer; interval: 80; onTriggered: addRow.settle() }
    property bool keepPick: false
    function settle() {
        settleTimer.stop()
        if (completion.text === field.text) {
            keepPick = pickedByKeys
            completion.refresh()
        }
        else
            completion.text = field.text
    }
    // The text's rows made now (Enter, Tab and the arrows never decide on an older text).
    function flush() {
        if (settleTimer.running || completion.text !== field.text)
            settle()
    }
    function rowAt(index) {
        return index >= 0 && index < completion.total && index < listView.count ? completion.get(index) : null
    }
    // The line speaks for the highlighted row if there is one, else for the text.
    function recheck() {
        if (!editing || field.text.trim().length === 0) {
            check = { status: "empty", words: "" }
            return
        }
        const row = rowAt(highlighted)
        check = checked(row ? row.path : field.text)
    }
    function begin() {
        editing = true
        listShut = false
        field.forceActiveFocus()
        settle()
    }
    function finish() {
        popup.close()
        editing = field.text.length > 0
        addRow.leaveUp()
    }
    function clear() {
        field.text = ""
        settle()
    }
    // The line as an adapter writes it; the rows follow it.
    function setText(value) {
        field.text = value
        field.cursorPosition = value.length
        listShut = false
        settle()
    }
    // Turned off (a Batch runs): the list closes; turned on again, the field
    // takes the keys back if it had them.
    property bool resumeEditing: false
    onEnabledChanged: {
        if (!enabled) {
            resumeEditing = editing && field.activeFocus
            popup.close()
        } else if (resumeEditing) {
            resumeEditing = false
            field.forceActiveFocus()
        }
    }
    // Open while there are rows to pick, closed on no match, on Esc, and
    // when the one row is the text itself.
    function place() {
        const one = listView.count === 1 && rowAt(0) && rowAt(0).completion === field.text
        const typedSomething = field.text.length > 0 || downAsked
        if (editing && field.activeFocus && listView.count > 0 && !listShut && typedSomething && !one) {
            popup.place()
            popup.open()
        } else {
            popup.close()
        }
    }
    // Down in an empty field lists the top level.
    property bool downAsked: false
    // Tab: the highlighted row, else the common start, one segment.
    function completeText() {
        flush()
        const row = rowAt(highlighted)
        return row ? row.completion : completion.complete(field.text)
    }
    function choose(index) {
        const row = rowAt(index)
        if (!row)
            return
        setText(row.completion)
    }
    // Adds what the field names, or every pasted line.
    function add(lines) {
        const result = adapter.add(lines)
        if (!result)
            return false
        if (result.notice && result.notice.length > 0)
            addRow.added(result.notice, result.undoable === true,
                         typeof result.serial === "number" ? result.serial : 0)
        addRow.addedWith(result)
        if (result.clear === true) {
            field.text = ""
            popup.close()
            settle()
        } else {
            recheck()
        }
        return result.clear === true
    }
    // Enter: the highlighted row, else what the text names; nothing named,
    // the line says why and nothing is added.
    function enter(ctrl) {
        flush()
        const row = rowAt(highlighted)
        const said = checked(row ? row.path : field.text)
        if (ctrl && typeof adapter.ctrlEnter === "function" && adapter.ctrlEnter(said))
            return
        if (row) {
            if (said.enter === "add")
                add([row.path])
            else if (said.enter === "reveal" && typeof adapter.reveal === "function")
                adapter.reveal(said)
            check = said
            return
        }
        if (field.text.trim().length === 0)
            return
        if (said.enter === "add")
            add([field.text])
        else if (said.enter === "reveal" && typeof adapter.reveal === "function")
            adapter.reveal(said)
        else
            check = said
    }
    // A pasted line that names one thing, or several lines: added at once;
    // anything else is inserted only.
    function pasted(text) {
        const lines = text.split(/\r?\n|\r/).map(line => line.trim()).filter(line => line.length > 0)
        if (lines.length > 1) {
            add(lines)
            return true
        }
        if (lines.length === 1 && field.text.length === 0) {
            const said = checked(lines[0])
            if (said.status === "adds") {
                add(lines)
                return true
            }
        }
        return false
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 0
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: Type.rowHeight
            Rectangle {
                anchors.fill: parent
                color: !addRow.editing && restHover.hovered && addRow.enabled ? Theme.stateHover : "transparent"
            }
            HoverHandler { id: restHover; enabled: !addRow.editing }
            TapHandler { enabled: !addRow.editing; onTapped: addRow.begin() }
            Text {
                id: plus
                objectName: addRow.namePrefix + "Plus"
                visible: !addRow.landingShown
                x: addRow.plusX
                width: addRow.plusWidth
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: addRow.plusAlignment
                text: "+"
                color: addRow.enabled ? Theme.textSecondary : Theme.textDisabled
                font.pointSize: Type.body
                Accessible.ignored: true
            }
            Text {
                objectName: addRow.namePrefix + "Rest"
                visible: !addRow.editing && !addRow.landingShown
                x: addRow.textX
                width: Math.max(0, parent.width - x - Type.padding)
                anchors.verticalCenter: parent.verticalCenter
                text: addRow.restText
                elide: Text.ElideRight
                color: addRow.enabled ? Theme.textMuted : Theme.textDisabled
                font.pointSize: Type.body
            }
            TextField {
                id: field
                objectName: addRow.namePrefix + "Field"
                visible: addRow.editing
                // Under the landing slot it keeps the keys, unseen.
                opacity: addRow.landingShown ? 0 : 1
                x: addRow.textX
                width: Math.max(0, parent.width - x)
                anchors.verticalCenter: parent.verticalCenter
                height: Type.rowHeight
                topPadding: 0
                bottomPadding: 0
                font.family: Type.fixedFamily
                placeholderText: addRow.placeholderText
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                // A path is code: left to right in a mirrored layout too.
                LayoutMirroring.enabled: false
                Accessible.name: addRow.accessibleName
                // The highlighted row while arrowing through them, else what Enter would do.
                Accessible.description: {
                    const row = addRow.highlighted >= 0 ? addRow.rowAt(addRow.highlighted) : null
                    return row ? row.spoken : checkLine.text.length > 0 ? checkLine.text : addRow.accessibleDescription
                }
                onTextEdited: {
                    addRow.listShut = false
                    // Lines dropped or typed in at once: added at once.
                    if (text.indexOf("\n") >= 0 || text.indexOf("\r") >= 0) {
                        const all = text
                        text = ""
                        // Nothing to add: the text stays, without the breaks.
                        if (!addRow.pasted(all)) {
                            text = all.replace(/\r?\n|\r/g, "")
                            cursorPosition = text.length
                            settleTimer.restart()
                        }
                        return
                    }
                    settleTimer.restart()
                }
                // The next segment Tab would write, after the caret.
                Text {
                    id: ghost
                    objectName: addRow.namePrefix + "Ghost"
                    readonly property string next: {
                        void completion.total
                        void addRow.highlighted
                        if (!addRow.editing || field.cursorPosition !== field.text.length || field.text.length === 0)
                            return ""
                        const row = addRow.rowAt(addRow.highlighted)
                        const whole = row ? row.completion : completion.text === field.text ? completion.complete(field.text) : ""
                        return whole.length > field.text.length && whole.toLowerCase().startsWith(field.text.toLowerCase())
                               ? whole.substring(field.text.length) : ""
                    }
                    visible: next.length > 0 && field.activeFocus
                    // After the caret, which stands at the end while it shows.
                    x: field.cursorRectangle.x + 1
                    anchors.verticalCenter: parent.verticalCenter
                    text: next
                    font: field.font
                    color: Theme.textMuted
                    Accessible.ignored: true
                }
                Keys.onPressed: event => {
                    const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                    if (event.matches(StandardKey.Paste)) {
                        if (addRow.pasted(Clipboard.text()))
                            event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Down || event.key === Qt.Key_PageDown) {
                        addRow.flush()
                        if (!popup.visible) {
                            addRow.downAsked = true
                            addRow.listShut = false
                            addRow.place()
                        }
                        if (listView.count > 0) {
                            const step = event.key === Qt.Key_PageDown ? 8 : 1
                            addRow.highlighted = Math.min(listView.count - 1, addRow.highlighted + step)
                            addRow.pickedByKeys = true
                            addRow.recheck()
                        }
                        event.accepted = true
                    } else if (event.key === Qt.Key_Up || event.key === Qt.Key_PageUp) {
                        if (addRow.highlighted > 0) {
                            const step = event.key === Qt.Key_PageUp ? 8 : 1
                            addRow.highlighted = Math.max(0, addRow.highlighted - step)
                            addRow.pickedByKeys = true
                        } else if (addRow.highlighted === 0) {
                            // Up from the first row: back to the text.
                            addRow.highlighted = -1
                            addRow.pickedByKeys = true
                        } else {
                            // Up from the text: back to the rows.
                            popup.close()
                            addRow.leaveUp()
                        }
                        addRow.recheck()
                        event.accepted = true
                    } else if (event.key === Qt.Key_Backtab) {
                        // Leaving backwards: the list goes with the field; never adds.
                        popup.close()
                        event.accepted = false
                    } else if (event.key === Qt.Key_Tab
                               || (event.key === Qt.Key_Right && cursorPosition === text.length && !ctrl)) {
                        const next = addRow.completeText()
                        if (next !== text) {
                            addRow.setText(next)
                            event.accepted = true
                        } else {
                            // Nothing to complete: Tab leaves the field (no trap), never adds.
                            if (event.key === Qt.Key_Tab)
                                popup.close()
                            event.accepted = false
                        }
                    } else if (event.key === Qt.Key_Backspace && ctrl) {
                        addRow.setText(addRow.completion.up(text))
                        event.accepted = true
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        addRow.enter(ctrl)
                        event.accepted = true
                    } else if (event.key === Qt.Key_Escape) {
                        if (popup.visible) {
                            popup.close()
                            addRow.listShut = true
                        } else {
                            addRow.clear()
                            addRow.finish()
                        }
                        event.accepted = true
                    }
                }
                // Focus gone: the text stays and nothing is added (a stray
                // click must never schedule a Command).
                onActiveFocusChanged: {
                    if (!activeFocus) {
                        popup.close()
                        addRow.downAsked = false
                        if (text.length === 0)
                            addRow.editing = false
                    }
                }
            }
            // The landing slot (DD-1): "↳" where the "+" stands, then where
            // the drop lands and how many by kind, or why not.
            Item {
                id: slot
                objectName: addRow.namePrefix + "Landing"
                visible: addRow.landingShown
                width: parent.width
                height: parent.height
                Accessible.role: Accessible.StaticText
                Accessible.name: addRow.landingDetail.length > 0 ? addRow.landingDetail
                               : addRow.landingRefused ? addRow.landingRefusal : landingWords.text
                Rectangle {
                    anchors.fill: parent
                    color: Theme.surface
                    Accessible.ignored: true
                }
                Text {
                    objectName: addRow.namePrefix + "LandingMark"
                    x: addRow.plusX
                    width: addRow.plusWidth
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: addRow.plusAlignment
                    text: "↳"
                    color: addRow.landingRefused ? Theme.error : Theme.focusRing
                    font.pointSize: Type.body
                    Accessible.ignored: true
                }
                Row {
                    id: landingRow
                    x: addRow.textX
                    width: Math.max(0, parent.width - x - Type.padding)
                    height: parent.height
                    spacing: Type.tight
                    clip: implicitWidth > width
                    ErrorGlyph {
                        objectName: addRow.namePrefix + "LandingGlyph"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: addRow.landingRefused
                    }
                    Label {
                        id: landingWords
                        objectName: addRow.namePrefix + "LandingText"
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        // Where, then the quiet counts; a refusal whole.
                        text: addRow.landingRefused ? addRow.landingRefusal : addRow.slotWords(addRow.landingWhere, addRow.landingParts)
                        width: Math.min(implicitWidth, landingRow.width - (addRow.landingRefused ? Type.iconSize + Type.tight : 0))
                        elide: Text.ElideRight
                        font.pointSize: Type.caption
                        color: addRow.landingRefused ? Theme.error : Theme.textSecondary
                        Accessible.ignored: true
                    }
                    // The parts that act - "→ 3 Commands", "⇄ 1 Service" - in the
                    // primary text with their glyphs: the one place they stand out.
                    Repeater {
                        model: addRow.landingRefused ? [] : addRow.landingParts.filter(part => part.kind === "command" || part.kind === "service")
                        delegate: Row {
                            required property var modelData
                            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                            spacing: Type.tight
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "·"
                                color: Theme.textMuted
                                font.pointSize: Type.caption
                                Accessible.ignored: true
                            }
                            KindIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                kind: modelData.kind
                                color: Theme.textPrimary
                            }
                            Label {
                                objectName: addRow.namePrefix + "LandingActs"
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: modelData.text
                                font.pointSize: Type.caption
                                color: Theme.textPrimary
                                Accessible.ignored: true
                            }
                        }
                    }
                }
                HoverHandler { id: slotHover }
                PlainToolTip {
                    visible: slotHover.hovered && addRow.landingDetail.length > 0
                    text: addRow.landingDetail
                    delay: 700
                }
                ParallelAnimation {
                    id: slotEnter
                    objectName: addRow.namePrefix + "LandingEnter"
                    YAnimator { target: slot; from: 4; to: 0; duration: Motion.enter; easing.type: Easing.OutCubic }
                    OpacityAnimator { target: slot; from: 0; to: 1; duration: Motion.enter; easing.type: Easing.OutCubic }
                }
                OpacityAnimator {
                    id: slotLeave
                    objectName: addRow.namePrefix + "LandingLeave"
                    target: slot
                    to: 0
                    duration: Motion.leave
                    easing.type: Easing.InCubic
                }
            }
            Popup {
                id: popup
                objectName: addRow.namePrefix + "Popup"
                // Under the field and its line, or above when the window has no room.
                function place() {
                    const below = addRow.Window.height - field.mapToItem(null, 0, field.height).y
                    const under = field.height + (checkRow.visible ? checkRow.height : 0) + addRow.heldBelow
                    y = below >= under + height + Type.tight ? under : -height
                }
                onAboutToShow: place()
                // A new list measures its columns afresh.
                onClosed: {
                    addRow.typeColumn = 0
                    addRow.noteColumn = 0
                }
                margins: 0
                x: field.x
                width: Math.min(addRow.popupMaxWidth, Math.max(Type.bodyPixels * 18, field.width))
                height: Math.min(listView.count, 8) * Type.rowHeight + (completion.similar ? Type.rowHeight : 0) + topPadding + bottomPadding
                padding: 1
                focus: false
                closePolicy: Popup.CloseOnPressOutsideParent
                background: Rectangle {
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.outline
                    radius: Type.radius
                }
                contentItem: ListView {
                    id: listView
                    objectName: addRow.namePrefix + "Candidates"
                    clip: true
                    model: completion
                    currentIndex: addRow.highlighted
                    highlightFollowsCurrentItem: false
                    onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    // Nothing is found: these are only near, and say so.
                    headerPositioning: ListView.OverlayHeader
                    header: SimilarHeading {
                        objectName: addRow.namePrefix + "Similar"
                        width: listView.width
                        height: completion.similar ? Type.rowHeight : 0
                        visible: completion.similar
                    }
                    delegate: PathAddRowCandidate {
                        width: listView.width
                        row: addRow
                    }
                }
            }
        }
        // What Enter would do, or why not, in words; a refusal with the glyph.
        RowLayout {
            id: checkRow
            objectName: addRow.namePrefix + "CheckRow"
            visible: addRow.editing && checkLine.text.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: addRow.textX
            spacing: Type.tight
            readonly property bool idle: field.text.length === 0 && addRow.idleWords.length > 0
            readonly property bool refused: idle || (addRow.check.quiet === false && addRow.check.status !== "empty")
            // The list sits under this line: it follows it.
            onVisibleChanged: if (popup.visible) popup.place()
            onHeightChanged: if (popup.visible) popup.place()
            ErrorGlyph {
                objectName: addRow.namePrefix + "CheckGlyph"
                visible: checkRow.refused
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (checkMetrics.height - height) / 2)
            }
            // The next curve's colour, before Enter (the Plot).
            Rectangle {
                objectName: addRow.namePrefix + "CheckColor"
                readonly property int place: typeof addRow.check.colorIndex === "number" ? addRow.check.colorIndex : -1
                visible: !checkRow.refused && place >= 0 && place < addRow.curveColors.length
                color: visible ? addRow.curveColors[place] : "transparent"
                implicitWidth: 8
                implicitHeight: 8
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (checkMetrics.height - 8) / 2)
                Accessible.ignored: true
            }
            Label {
                id: checkLine
                objectName: addRow.namePrefix + "Check"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: {
                    if (checkRow.idle)
                        return addRow.idleWords
                    const words = addRow.check.words || addRow.check.message || ""
                    if (words.length === 0)
                        return ""
                    const parts = [words]
                    if ((!checkRow.refused || completion.similar) && addRow.check.way && addRow.check.way.length > 0)
                        parts.push(addRow.check.way)
                    if (completion.total > completion.limit && addRow.listView.count > 0)
                        parts.push(qsTr("%L1 of %L2 shown · type more of the path").arg(addRow.listView.count).arg(completion.total))
                    if (addRow.checkTail.length > 0)
                        parts.push(addRow.checkTail)
                    return parts.join(" · ")
                }
                font.pointSize: Type.caption
                color: checkRow.refused ? Theme.error : Theme.textSecondary
                FontMetrics { id: checkMetrics; font: checkLine.font }
            }
            // Changes are off: one click lets the row's words come true.
            LinkButton {
                objectName: addRow.namePrefix + "AllowChanges"
                visible: addRow.check.allow === true && !!addRow.facet && addRow.facet.allowMutations === false
                Layout.alignment: Qt.AlignTop
                font.pointSize: Type.caption
                text: qsTr("Allow changes")
                onClicked: {
                    addRow.facet.allowMutations = true
                    field.forceActiveFocus()
                    addRow.settle()
                }
            }
        }
    }
    readonly property alias listView: listView
    // The device or what is held changed under the text: the rows and their
    // notes, and what Enter would do, again.
    function sourceMoved() {
        if (addRow.editing && popup.visible && !settleTimer.running)
            refreshTimer.restart()
        else if (addRow.editing)
            addRow.recheck()
    }
    Connections {
        target: addRow.facet && typeof addRow.facet.stateChanged === "function" ? addRow.facet : null
        ignoreUnknownSignals: true
        function onStateChanged() { addRow.sourceMoved() }
    }
    // A facet says it with changed().
    Connections {
        target: addRow.facet && typeof addRow.facet.stateChanged !== "function" ? addRow.facet : null
        ignoreUnknownSignals: true
        function onChanged() { addRow.sourceMoved() }
    }
    Timer { id: refreshTimer; interval: 200; onTriggered: if (addRow.editing) completion.refresh() }
}
