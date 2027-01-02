// One ordered recipe over a BatchList (the host's Batch); no client, timer or
// byte codec.
// The header with its status line, then the list of items beside (720 px and
// wider) or above the selected item's pane, which is Details' (EndpointPanel)
// word for word (Details layout spec §8). Each item says what it does by
// glyph and verb (Read, Write, Execute, Call); until a run the status line
// and Execute's tooltip name the Commands and Services it would run (DD-2).
// A group dropped or added brings everything under it; its notice offers
// Undo and "Keep only the reads". Ctrl+C copies items in the "+" row's own
// form, so a Batch pastes into a Batch. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ThemedPane {
    id: panel
    // The Batch the panel shows and drives: a BatchList. It defaults from
    // `provider`, so a host with a PanelProvider sets that alone, and a host
    // with a Batch of its own sets this alone; null shows an empty Batch.
    property BatchList batch: provider && provider.batch ? provider.batch : null
    // The host's provider, optional: it supplies `batch` and `drops`.
    property var provider: null
    // A drag from the Device tree: its plan and its effect (a TreeDrops). Null offers none.
    property TreeDrops drops: provider && provider.drops ? provider.drops : null
    readonly property int batchCount: batch ? batch.count : 0
    // An operation of the Batch's source is in flight.
    readonly property bool batchBusy: !!batch && batch.busy
    // No fading and no flashes, here and in the item's pane.
    property bool reducedMotion: Motion.reduced
    // The folds of every item's values, by item (uid), for the panel's life.
    FoldMemory { id: batchFolds }
    property int providerRevision: 0
    objectName: "batchPane"
    // No horizontal padding: the list's stripes and fills span it; text
    // stands on L and R (Type.padding), the header's as Details'.
    padding: 0
    implicitHeight: batchLayout.implicitHeight + 2 * Type.groupSpacing
    // The family's surface: no card, no radius (BA-4c); the family's colours
    // for its own controls, as Details sets them (Clear reads as a control).
    background: Rectangle { color: Theme.surfaceWindow }
    // The panel's one primary action, as Details' (BA-4c).
    component AccentButton: Button {
        font.weight: Type.headingWeight
        palette.button: Theme.accent
        palette.buttonText: Theme.accentForeground
        palette.brightText: Theme.accentForeground
        palette.disabled.button: Theme.surfaceDisabled
        palette.disabled.buttonText: Theme.textDisabled
    }
    // The list's column labels: caption, Regular, textSecondary.
    component ColumnLabel: Label {
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pointSize: Type.caption
        color: Theme.textSecondary
        verticalAlignment: Text.AlignVCenter
        Accessible.ignored: true
    }
    // The widths of the list's fixed columns: the item number, the kind
    // (the widest kind word or its label) and the outcome (the widest shown,
    // growing only, from its label's width, at most 35 % of the list).
    // The labels' own font (the panel's family), at the caption size. The
    // widths read the font, so they follow a zoom (a method call alone would
    // not make them).
    FontMetrics {
        id: captionFixed
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
    }
    FontMetrics {
        id: captionFont
        font.family: panel.font.family
        font.pointSize: Type.caption
    }
    readonly property real numberWidth: {
        void captionFixed.font
        return Math.ceil(captionFixed.advanceWidth("32"))
    }
    readonly property real kindWidth: {
        void captionFont.font
        return Math.ceil(Math.max(Type.iconSize + Type.tight + Math.max(captionFont.advanceWidth(kindWord("read")),
                                                                         captionFont.advanceWidth(kindWord("write")),
                                                                         captionFont.advanceWidth(kindWord("command")),
                                                                         captionFont.advanceWidth(kindWord("service"))),
                                  captionFont.advanceWidth(qsTr("Operation"))))
    }
    property real outcomeSeen: 0
    function noteOutcome(width) { if (width > outcomeSeen) outcomeSeen = width }
    // A zoom measures the outcomes again.
    Connections { target: Type; function onCaptionChanged() { panel.outcomeSeen = 0 } }
    readonly property real outcomeWidth: {
        void captionFont.font
        return Math.ceil(Math.min(Math.max(captionFont.advanceWidth(qsTr("Outcome")), outcomeSeen),
                                  Math.max(Type.bodyPixels * 4, items.width * 0.35)))
    }
    // The list's columns: | 6 | # | 12 | Operation | 12 | Item | 12 | Outcome | 12 | … × | 6 |
    // by default. # keeps the left end and the row's … × the right; the user
    // moves and sizes the three between (CO-1, the client's
    // doc/COLUMNS_IN_EVERY_VIEW.md). kindX is where the first of them starts,
    // under which the "+" row writes.
    readonly property real kindX: Type.padding + listParts.number + Type.columnGap
    ColumnArrangement {
        id: listColumns
        objectName: "batchListColumnLayout"
        key: "batch.list"
        columns: [
            {id: "number", title: qsTr("#"), kind: "glyph", anchor: "start"},
            {id: "operation", title: qsTr("Operation"), kind: "text"},
            {id: "item", title: qsTr("Item"), kind: "name"},
            {id: "outcome", title: qsTr("Outcome"), kind: "text"},
            {id: "actions", title: "", kind: "action", anchor: "end"}
        ]
    }
    // The widths the user gave, in pixels at this zoom; a column never takes
    // more than 60 % of the list.
    readonly property var listUserWidths: {
        void listColumns.revision
        const out = {}
        for (const id of ["number", "operation", "item", "outcome"]) {
            const ems = listColumns.widthEms(id)
            if (ems > 0)
                out[id] = id === "item" ? ems * Type.bodyPixels : Math.min(ems * Type.bodyPixels, items.width * 0.6)
        }
        return out
    }
    // Operation keeps at least its glyph, Outcome its first characters; a
    // narrower verb or outcome is cut.
    readonly property real operationWidth: listUserWidths.operation > 0
        ? Math.max(Type.iconSize + Type.tight, listUserWidths.operation) : kindWidth
    readonly property real outcomeColumn: listUserWidths.outcome > 0
        ? Math.max(Math.min(Type.nameFloor, outcomeWidth), listUserWidths.outcome) : outcomeWidth
    readonly property real actionsWidth: Type.rowHeight * 2
    QtObject {
        id: listParts
        // "#" as the user made it, never under its numbers.
        readonly property real number: Math.max(panel.numberWidth, panel.listUserWidths.number || 0)
    }
    function listColumnWidth(id) {
        return id === "number" ? listParts.number : id === "operation" ? operationWidth
             : id === "outcome" ? outcomeColumn : id === "actions" ? actionsWidth : 0
    }
    // Item takes what the others leave, or less when the user narrowed it;
    // what it leaves then stays before the row's … ×.
    readonly property real itemRoom: {
        void listColumns.revision
        const order = listColumns.order
        let others = 0
        for (const id of order)
            others += listColumnWidth(id)
        return Math.max(0, items.width - 2 * Type.padding - others - (order.length - 1) * Type.columnGap)
    }
    readonly property real itemWidth: listUserWidths.item > 0
        ? Math.min(itemRoom, Math.max(Type.nameFloor, listUserWidths.item)) : itemRoom
    // Where each column starts, in the header and in every row.
    readonly property var listColumnX: {
        void listColumns.revision
        const out = {}
        let x = Type.padding
        for (const id of listColumns.order) {
            if (id === "actions")
                continue
            out[id] = x
            x += (id === "item" ? itemWidth : listColumnWidth(id)) + Type.columnGap
        }
        out.actions = items.width - Type.padding - actionsWidth
        return out
    }
    readonly property var listTitles: ({number: qsTr("#"), operation: qsTr("Operation"), item: qsTr("Item"),
                                        outcome: qsTr("Outcome")})
    // The header's columns as laid out now, left to right.
    readonly property var listCells: {
        void listColumns.revision
        const out = []
        const least = {number: numberWidth, operation: Type.iconSize + Type.tight, item: Type.nameFloor,
                       outcome: Math.min(Type.nameFloor, outcomeWidth)}
        for (const id of listColumns.order) {
            if (id === "actions")
                continue
            out.push({id: id, x: listColumnX[id], width: id === "item" ? itemWidth : listColumnWidth(id),
                      title: listTitles[id], movable: id !== "number", resizable: true, fixed: id === "number",
                      flex: id === "item" && !listUserWidths.item, min: least[id],
                      max: id === "item" ? 0 : items.width * 0.6})
        }
        return out
    }
    // Whether the items can be moved now: by the keys, the menu or a drag.
    readonly property bool canReorder: !batchBusy && !pending && batchCount > 1
    // An item's verb in the Operation column, Details' verbs (DD-2): what it
    // does, beside its glyph.
    function kindWord(operation) {
        return operation === "read" ? qsTr("Read")
             : operation === "write" ? qsTr("Write")
             : operation === "command" ? qsTr("Execute")
             : operation === "service" ? qsTr("Call") : operation
    }
    // What the item works on, in the kinds' words (NT-1): the verb alone
    // does not say whether it is a Field, a Command or a Service.
    function kindNoun(operation) {
        return operation === "command" ? qsTr("Command")
             : operation === "service" ? qsTr("Service") : qsTr("Field")
    }
    // The glyph beside it: a value's ring for a read or a write, the
    // Command's arrow, the Service's two.
    function kindGlyph(operation) {
        return operation === "command" ? "command" : operation === "service" ? "service" : "value"
    }
    // What the Batch holds by kind, where the provider says (DD-2's guard).
    readonly property var kinds: {
        void providerRevision
        return batch && batch.kinds ? batch.kinds : ({})
    }
    readonly property int acts: (kinds.commands || 0) + (kinds.services || 0)
    // The Batch's transfers (BA-5): a Batch longer than the device takes in
    // one runs as consecutive transfers; with two or more each opens with a
    // section header of its own state and time. A host's list has none.
    readonly property var transfers: {
        void providerRevision
        // A QVariantList arrives as a sequence, not an Array: copied into one.
        const list = batch ? batch.transfers : null
        return list && typeof list.length === "number" ? Array.from(list) : []
    }
    readonly property int transferCount: transfers.length
    readonly property var limits: {
        void providerRevision
        return batch && batch.limits ? batch.limits : ({})
    }
    // "Execute from item 40" after a stopped run; 0 when none.
    readonly property int resumeFrom: {
        void providerRevision
        return batch ? batch.resumeFrom : 0
    }
    // An item's transfer as its section header shows it, null when there is one transfer.
    function transferOf(row) {
        if (transferCount < 2)
            return null
        for (let at = 0; at < transfers.length; ++at)
            if (row + 1 >= transfers[at].first && row + 1 <= transfers[at].last)
                return transfers[at]
        return null
    }
    // The way on after a stop. (An object's own, not the panel's: every root
    // property is in the API listing.)
    QtObject {
        id: wayOn
        // The first item the stopped run left unsent, from 1; 0 with none.
        readonly property int firstUnsent: {
            for (let at = 0; at < panel.transfers.length; ++at)
                if (panel.transfers[at].state === "notSent")
                    return panel.transfers[at].first
            return 0
        }
        // The item the run stopped at, where the run can go on from it again:
        // one that was sent. 0 with none.
        readonly property int stoppedAt: panel.resumeFrom > 0 && (firstUnsent === 0 || panel.resumeFrom < firstUnsent)
                                         ? panel.resumeFrom : 0
        // What is asked before the Batch goes from row on, or all of it with -1; null when nothing.
        function question(row) {
            const asked = !panel.batch ? null : typeof panel.batch.question === "function" ? panel.batch.question(row)
                        : typeof panel.batch.repeatWords === "function" ? { reason: panel.batch.repeatWords(row) } : null
            return asked && (asked.title || asked.text || asked.reason) ? asked : null
        }
        // Execute Batch: it asks first, once for all of it, when the device wants a person asked about a Command in it, or
        // when it would send again what a run that did not end may have done.
        function executeAll() {
            const asked = question(-1)
            if (asked)
                repeatDialog.askFrom(-1, asked)
            else
                send(-1)
        }
        // From row on, or all of it with -1, with nobody asked.
        function send(row) {
            repeatDialog.notRun = ""
            return row >= 0 ? panel.batch.executeFrom(row) : panel.batch.execute()
        }
    }

    // Execute's tooltip: what it sends - in how many transfers - and the
    // Commands and Services it runs.
    readonly property string executeTip: {
        const items = kinds.items || batchCount
        if (transferCount > 1)
            return acts > 0 ? qsTr("Sends %L1 items in %L2 transfers, in order: %3. This cannot be undone.").arg(items).arg(transferCount).arg(actsWords())
                            : qsTr("Sends %L1 items in %L2 transfers, in order. This cannot be undone.").arg(items).arg(transferCount)
        return acts > 0 ? qsTr("Sends %L1 items in order: %2. This cannot be undone.").arg(items).arg(actsWords())
                        : qsTr("Sends every item in one request, in order. This cannot be undone.")
    }
    // The header's count: "70 items · 3 transfers"; one transfer draws nothing new.
    readonly property string countWords: {
        const items = batchCount === 1 ? qsTr("1 item") : qsTr("%L1 items").arg(batchCount)
        return transferCount > 1 ? qsTr("%1 · %L2 transfers").arg(items).arg(transferCount) : items
    }
    // What one transfer of this device takes, for the count's tooltip.
    readonly property string limitsWords: limits.items > 0
        ? qsTr("This device takes up to %L1 items, %L2 request bytes and %L3 reply bytes in one transfer. The Batch holds %L4 items at most.")
              .arg(limits.items).arg(limits.requestBytes).arg(limits.replyBytes).arg(limits.most || 1024)
        : ""
    // "runs 4 Commands and calls 1 Service"
    function actsWords() {
        const parts = []
        if (kinds.commands > 0)
            parts.push(kinds.commands === 1 ? qsTr("runs 1 Command") : qsTr("runs %L1 Commands").arg(kinds.commands))
        if (kinds.services > 0)
            parts.push(kinds.services === 1 ? qsTr("calls 1 Service") : qsTr("calls %L1 Services").arg(kinds.services))
        return parts.join(qsTr(" and "))
    }
    // An item in the "+" row's own form: "device/Config", "device/Setpoint = 3",
    // "control/Scale value=2 factor=3" - a Batch pastes into a Batch.
    function lineOf(name, operation, line) {
        if (line.length === 0)
            return name
        if (operation === "write" && line.indexOf("=") < 0)
            return name + " = " + line
        return name + " " + line
    }
    // The status line, never empty: the provider's words, or what to do.
    readonly property string statusText: {
        void providerRevision
        const notRun = repeatDialog.notRun
        if (batch && batch.status.length > 0)
            return notRun.length > 0 ? notRun + " " + batch.status : batch.status
        if (notRun.length > 0)
            return notRun
        return batchCount > 0 ? qsTr("Not executed yet")
            : qsTr("Add Fields, Commands and Services; Execute Batch sends them in one request, in order.")
    }
    // A run ended: the status line's time flashes once, as Details' does.
    readonly property bool pending: !!batch && batch.pending
    property bool wasPending: false
    property int statusFlashes: 0
    onPendingChanged: {
        if (pending) {
            wasPending = true
        } else if (wasPending) {
            wasPending = false
            if (!reducedMotion && !batch.attention && batchStatusTime.text.length > 0 && batchStatusTime.fits) {
                ++statusFlashes
                batchStatusFlash.restart()
            }
        }
    }
    ColumnLayout {
        id: batchLayout
        anchors.fill: parent
        anchors.topMargin: Type.groupSpacing
        anchors.bottomMargin: Type.groupSpacing
        spacing: 0
        // The header (BA-4c, BA-5): the fold with "70 items · 3 transfers",
        // Clear flat beside it, Execute Batch the accent ending on R.
        RowLayout {
            objectName: "batchHeader"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            Layout.preferredHeight: Type.controlHeight
            spacing: Type.spacing
            FoldTitle {
                id: expanded
                objectName: "batchToggle"
                text: qsTr("Batch")
                countText: panel.countWords
                checked: false
                ToolTip.visible: hovered && panel.limitsWords.length > 0
                ToolTip.delay: 700
                ToolTip.text: panel.limitsWords
                Accessible.description: panel.limitsWords
            }
            Button {
                objectName: "clearBatchButton"
                text: qsTr("Clear")
                flat: true
                enabled: panel.batchCount > 0 && !panel.pending && !panel.batchBusy
                Layout.preferredHeight: Type.controlHeight
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Remove every item. Ctrl+Z puts them back.")
                Accessible.description: ToolTip.text
                onClicked: {
                    panel.tell("", 0, false)
                    if (panel.batch)
                        panel.batch.clear()
                }
            }
            Item { Layout.fillWidth: true }
            // While the Batch runs it says so, and keeps its width.
            AccentButton {
                id: executeBatch
                objectName: "executeBatchButton"
                text: panel.pending ? qsTr("Sending…") : qsTr("Execute Batch")
                enabled: !!panel.batch && panel.batch.canExecute && !panel.pending
                Layout.preferredHeight: Type.controlHeight
                Layout.minimumWidth: Math.ceil(Math.max(executeWords.advanceWidth, sendingWords.advanceWidth))
                                     + leftPadding + rightPadding
                TextMetrics { id: executeWords; font: executeBatch.font; text: qsTr("Execute Batch") }
                TextMetrics { id: sendingWords; font: executeBatch.font; text: qsTr("Sending…") }
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: panel.executeTip
                Accessible.description: ToolTip.text
                onClicked: {
                    panel.tell("", 0, false)
                    if (panel.batch)
                        wayOn.executeAll()
                }
            }
        }
        // The status line (BA-4c, Details layout §8): what the Batch is doing
        // or did, in words, always shown; a failure with the glyph and its
        // words in the primary text colour, never by colour alone.
        RowLayout {
            objectName: "batchStatus"
            Layout.fillWidth: true
            Layout.topMargin: Type.tight
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.spacing
            ErrorGlyph {
                objectName: "batchStatusGlyph"
                visible: repeatDialog.notRun.length > 0 || (!!panel.batch && panel.batch.attention)
                color: repeatDialog.notRun.length > 0 ? Theme.warning : Theme.error
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: Math.max(0, (batchStatusMetrics.height - height) / 2)
            }
            Label {
                id: batchStatusLabel
                objectName: "batchOutcomeLabel"
                textFormat: Text.PlainText
                text: panel.statusText
                color: repeatDialog.notRun.length > 0 || (panel.batch && panel.batch.attention) ? Theme.textPrimary : Theme.textSecondary
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
                // Narrow, the words of a stop take five.
                maximumLineCount: batchSplit.sideBySide ? 3 : 5
                elide: Text.ElideRight
                Layout.fillWidth: true
                Accessible.name: text
                FontMetrics { id: batchStatusMetrics; font: batchStatusLabel.font }
                // The run's time, flashed once in the accent when it ends.
                Label {
                    id: batchStatusTime
                    objectName: "batchStatusTime"
                    readonly property var found: /\b\d{1,2}:\d{2}:\d{2}\b/.exec(batchStatusLabel.text)
                    readonly property bool fits: batchStatusLabel.lineCount === 1 && !batchStatusLabel.truncated
                    text: found ? found[0] : ""
                    x: found ? Math.round(batchStatusPrefix.advanceWidth) : 0
                    height: batchStatusMetrics.height
                    textFormat: Text.PlainText
                    font: batchStatusLabel.font
                    color: Theme.accent
                    opacity: 0
                    visible: text.length > 0 && fits
                    Accessible.ignored: true
                    TextMetrics {
                        id: batchStatusPrefix
                        font: batchStatusLabel.font
                        text: batchStatusTime.found ? batchStatusLabel.text.substring(0, batchStatusTime.found.index) : ""
                    }
                }
                OpacityAnimator {
                    id: batchStatusFlash
                    target: batchStatusTime
                    from: 1
                    to: 0
                    duration: Motion.flash
                    easing.type: Easing.InQuad
                }
            }
        }
        // The way on after a stop, under the words that say why: what was never
        // sent goes at once; going again from the item the run stopped at asks
        // first when something there may have run (BA-5).
        Flow {
            objectName: "batchWayOn"
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: 12
            // Not from the links' own visibility: in a hidden row they read hidden.
            visible: wayOn.stoppedAt > 0 || (wayOn.firstUnsent > 0 && !panel.pending)
            LinkButton {
                id: unsentLink
                objectName: "batchExecuteUnsent"
                visible: wayOn.firstUnsent > 0 && !panel.pending
                font.pointSize: Type.caption
                text: wayOn.firstUnsent === panel.batchCount ? qsTr("Execute item %L1").arg(panel.batchCount)
                      : qsTr("Execute items %L1-%L2").arg(wayOn.firstUnsent).arg(panel.batchCount)
                enabled: panel.canExecuteFrom(wayOn.firstUnsent - 1, panel.providerRevision)
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: (wayOn.firstUnsent === panel.batchCount ? qsTr("Sends item %L1.").arg(panel.batchCount)
                               : qsTr("Sends items %L1 to %L2.").arg(wayOn.firstUnsent).arg(panel.batchCount))
                              + (wayOn.firstUnsent > 1 ? " " + qsTr("The items before keep their outcomes.") : "")
                              + " " + qsTr("Commands and Services among them run.")
                onClicked: panel.executeFromAfterAsking(wayOn.firstUnsent - 1)
            }
            LinkButton {
                id: againLink
                objectName: "batchResume"
                visible: wayOn.stoppedAt > 0
                font.pointSize: Type.caption
                text: qsTr("Execute again from item %L1").arg(wayOn.stoppedAt)
                enabled: panel.canExecuteFrom(wayOn.stoppedAt - 1, panel.providerRevision)
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: qsTr("Sends items %L1 to %L2 again, in transfers made afresh. This cannot be undone.")
                              .arg(wayOn.stoppedAt).arg(panel.batchCount)
                onClicked: panel.executeFromAfterAsking(wayOn.stoppedAt - 1)
            }
        }
        // The list beside the item's pane from 720 px; narrower, the list
        // above (its rows up to eight, then it scrolls) and the pane below.
        SplitView {
            id: batchSplit
            objectName: "batchSplit"
            visible: expanded.checked
            orientation: width >= 720 ? Qt.Horizontal : Qt.Vertical
            readonly property bool sideBySide: orientation === Qt.Horizontal
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: Type.groupSpacing
            Layout.minimumHeight: sideBySide ? 220 : 320
            Layout.preferredHeight: sideBySide ? 220 : 420
            // A 1 px rule between them, dragged from a few pixels either side.
            handle: Rectangle {
                objectName: "batchSplitHandle"
                implicitWidth: 1
                implicitHeight: 1
                color: SplitHandle.pressed || SplitHandle.hovered ? Theme.outline : Theme.outlineVariant
                containmentMask: Item {
                    x: batchSplit.sideBySide ? -3 : 0
                    y: batchSplit.sideBySide ? 0 : -3
                    width: batchSplit.sideBySide ? 7 : batchSplit.width
                    height: batchSplit.sideBySide ? batchSplit.height : 7
                }
            }
            Item {
                id: listColumn
                objectName: "batchListColumn"
                SplitView.preferredWidth: Math.max(320, Math.min(760, Math.floor(batchSplit.width * 0.6)))
                SplitView.minimumWidth: batchSplit.sideBySide ? 320 : 0
                SplitView.fillWidth: false
                // Narrow: the header, up to eight rows, the "+" row and its
                // notice; then the list scrolls.
                SplitView.preferredHeight: listHeader.height + Math.min(Math.max(items.count, 1), 8) * Type.rowHeight
                                           + batchAdd.height + (batchNoticeRow.visible ? batchNoticeRow.height + Type.tight : 0)
                SplitView.minimumHeight: batchSplit.sideBySide ? 0 : Type.rowHeight * 4
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    // The list's header row (family A9): "#" over the numbers,
                    // "Operation", "Item", "Outcome" over the outcomes, the rule.
                    Item {
                        id: listHeader
                        objectName: "batchListHeader"
                        z: 1 // the resize guide lies over the rows
                        Layout.fillWidth: true
                        Layout.preferredHeight: Type.rowHeight
                        Accessible.role: Accessible.ColumnHeader
                        Accessible.name: panel.listCells.map(function(cell) { return cell.title }).join(", ")
                        ColumnLabel {
                            objectName: "batchListNumberLabel"
                            x: panel.listColumnX.number
                            width: listParts.number
                            height: parent.height
                            text: qsTr("#")
                            horizontalAlignment: Text.AlignRight
                        }
                        ColumnLabel {
                            objectName: "batchListOperationLabel"
                            x: panel.listColumnX.operation
                            width: panel.operationWidth
                            height: parent.height
                            text: qsTr("Operation")
                        }
                        ColumnLabel {
                            objectName: "batchListItemLabel"
                            x: panel.listColumnX.item
                            width: panel.itemWidth
                            height: parent.height
                            text: qsTr("Item")
                        }
                        ColumnLabel {
                            objectName: "batchListOutcomeLabel"
                            x: panel.listColumnX.outcome
                            width: panel.outcomeColumn
                            height: parent.height
                            text: qsTr("Outcome")
                            horizontalAlignment: Text.AlignRight
                        }
                        // CO-1: drag a gap to size a column, a title to move
                        // it, right-click for the columns; one Tab stop.
                        ColumnHeader {
                            objectName: "batchListColumnHeader"
                            anchors.fill: parent
                            layout: listColumns
                            cells: panel.listCells
                            gap: Type.columnGap
                            // The room a narrowed Item leaves before the row's × .
                            spare: {
                                const last = panel.listCells[panel.listCells.length - 1]
                                return last ? Math.max(0, panel.listColumnX.actions - Type.columnGap - last.x - last.width) : 0
                            }
                            guideHeight: items.height
                            onLeave: items.forceActiveFocus()
                        }
                        Rectangle {
                            objectName: "batchListRule"
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 1
                            color: Theme.outlineVariant
                        }
                    }
                    ListView {
                        id: items
                        objectName: "batchList"
                        Layout.fillWidth: true
                        // As tall as its rows up to the room left, so the "+"
                        // row stands directly under the last item.
                        readonly property real room: Math.max(Type.rowHeight, listColumn.height - listHeader.height - batchAdd.height
                                                              - (batchNoticeRow.visible ? batchNoticeRow.height + Type.tight : 0))
                        Layout.preferredHeight: Math.min(contentHeight, room)
                        model: panel.batch ? panel.batch.items : null
                        clip: true
                        activeFocusOnTab: true
                        boundsBehavior: Flickable.StopAtBounds
                        // A mouse drag moves an item (BA-4c); the wheel, touch
                        // and the scroll bar scroll.
                        acceptedButtons: Qt.NoButton
                        // The current item is the one in the pane; the row draws
                        // its own square fill (§7), so there is no highlight.
                        highlightFollowsCurrentItem: false
                        // A Batch of two transfers or more (BA-5): each opens with
                        // its header, the first too; one transfer draws nothing new.
                        section.property: panel.transferCount > 1 ? "transfer" : ""
                        section.criteria: ViewSection.FullString
                        // The current transfer's heading stays in sight.
                        section.labelPositioning: ViewSection.InlineLabels | ViewSection.CurrentLabelAtStart
                        section.delegate: Item {
                            id: header
                            objectName: "batchTransferHeader"
                            required property string section
                            readonly property var transfer: {
                                void panel.providerRevision
                                const at = Number(section) - 1
                                return at >= 0 && at < panel.transfers.length ? panel.transfers[at] : null
                            }
                            readonly property string title: !transfer ? ""
                                : items.width >= 360 ? qsTr("Transfer %L1 of %L2 · items %L3-%L4").arg(transfer.index).arg(panel.transferCount)
                                                           .arg(transfer.first).arg(transfer.last)
                                : qsTr("Transfer %L1 of %L2 · %L3-%L4").arg(transfer.index).arg(panel.transferCount)
                                      .arg(transfer.first).arg(transfer.last)
                            width: items.width
                            height: Type.rowHeight
                            Accessible.role: Accessible.Heading
                            Accessible.name: transfer ? qsTr("%1, %2").arg(title).arg(stateWords) : ""
                            // The first transfer a stop left unsent says where.
                            readonly property bool stoppedHere: !!transfer && wayOn.stoppedAt > 0 && transfer.first === wayOn.firstUnsent
                            readonly property string stateWords: !transfer ? ""
                                : stoppedHere && items.width >= 480 ? qsTr("not sent, stopped at item %L1").arg(wayOn.stoppedAt)
                                : transfer.stateText
                            readonly property string tip: !transfer ? "" : stoppedHere
                                ? qsTr("A run stops before the next transfer when an item is not done. %1").arg(transfer.why) : transfer.why
                            Accessible.description: tip
                            // Rows pass under the heading that stays.
                            Rectangle { anchors.fill: parent; color: Theme.surfaceWindow }
                            HoverHandler { id: headerHover }
                            PlainToolTip {
                                visible: headerHover.hovered && !!header.transfer
                                text: header.tip
                                delay: 700
                            }
                            Label {
                                id: headerTitle
                                objectName: "batchTransferTitle"
                                x: Type.padding
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, parent.width - Type.padding * 2 - headerState.implicitWidth - Type.spacing * 2)
                                textFormat: Text.PlainText
                                text: header.title
                                elide: Text.ElideRight
                                font.pointSize: Type.caption
                                color: Theme.textSecondary
                            }
                            // A 1 px rule from the words to the state.
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                x: headerTitle.x + headerTitle.width + Type.spacing
                                width: Math.max(0, headerState.x - Type.spacing - x)
                                height: 1
                                color: Theme.outlineVariant
                                Accessible.ignored: true
                            }
                            Label {
                                id: headerState
                                objectName: "batchTransferState"
                                anchors.right: parent.right
                                anchors.rightMargin: Type.padding + Type.rowHeight * 2 + Type.columnGap
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: header.stateWords
                                font.family: Type.fixedFamily
                                font.pointSize: Type.caption
                                color: Theme.textMuted
                            }
                        }
                        onCurrentIndexChanged: {
                            if (currentIndex >= 0 && panel.batch && currentIndex !== panel.batch.selection)
                                panel.batch.select(currentIndex)
                            Qt.callLater(underHeading.clear)
                        }
                        // A row reached with Up never stays under the heading
                        // that stays at the top.
                        QtObject {
                            id: underHeading
                            function clear() {
                                const row = items.currentItem
                                if (row && panel.transferCount > 1 && row.y - items.contentY < Type.rowHeight)
                                    items.contentY = Math.max(items.originY, row.y - Type.rowHeight)
                            }
                        }
                        // Down from the last item, or Insert, goes to the "+" row.
                        Keys.onUpPressed: event => {
                            if (event.modifiers & Qt.AltModifier) {
                                panel.moveCurrent(-1)
                                event.accepted = true
                            } else {
                                event.accepted = false
                            }
                        }
                        Keys.onDeletePressed: event => {
                            if (items.currentIndex >= 0 && !panel.pending && !panel.batchBusy)
                                panel.batch.remove(items.currentIndex)
                            event.accepted = true
                        }
                        Keys.onDownPressed: event => {
                            if (event.modifiers & Qt.AltModifier) {
                                panel.moveCurrent(1)
                                event.accepted = true
                            } else if (batchAdd.visible && items.currentIndex >= items.count - 1) {
                                batchAdd.begin()
                                event.accepted = true
                            } else {
                                event.accepted = false
                            }
                        }
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Insert && batchAdd.visible) {
                                batchAdd.begin()
                                event.accepted = true
                            } else if (event.key === Qt.Key_C && event.modifiers === (Qt.AltModifier | Qt.ShiftModifier)) {
                                // The item's path alone, as the Watchlist's Alt+Shift+C (NT-1).
                                panel.copyPath(items.currentIndex)
                                event.accepted = true
                            } else if (event.matches(StandardKey.Copy) || (event.key === Qt.Key_C
                                       && (event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier))) {
                                // Ctrl+C the current item, Ctrl+Shift+C every item.
                                panel.copyItems(event.modifiers & Qt.ShiftModifier ? -1 : items.currentIndex)
                                event.accepted = true
                            } else if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier)
                                       && !(event.modifiers & (Qt.ShiftModifier | Qt.AltModifier))) {
                                panel.duplicateItem(items.currentIndex)
                                event.accepted = true
                            } else if ((event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) || event.key === Qt.Key_Menu) {
                                if (items.currentIndex >= 0)
                                    panel.openRowMenu(items.currentIndex, items.currentItem)
                                event.accepted = true
                            }
                        }
                        // A drag in progress (BA-4c): the item dragged and the gap
                        // it would drop into, 0 to count; -1 when none.
                        property int dragFrom: -1
                        property int dragSlot: -1
                        readonly property bool dragMoves: dragFrom >= 0 && dragSlot >= 0
                                                          && dragSlot !== dragFrom && dragSlot !== dragFrom + 1
                        // Where a dragged item would land: a 2 px accent line in the gap.
                        Rectangle {
                            objectName: "batchMoveLine"
                            visible: items.dragMoves
                            z: 3
                            x: 0
                            y: Math.max(0, panel.slotY(items.dragSlot, items.contentHeight) - 1)
                            width: items.width
                            height: 2
                            color: Theme.accent
                            Accessible.ignored: true
                        }
                        // One line per item (family rows): the number, the kind,
                        // the path with its values, the outcome; 22 px, striped.
                        delegate: Item {
                            id: item
                            objectName: "batchRow"
                            required property int index
                            required property string name
                            required property string operation
                            required property string status
                            required property bool hasValue
                            required property bool historical
                            required property var model
                            // A host's own list may lack these roles.
                            readonly property string line: typeof model.line === "string" ? model.line : ""
                            readonly property bool changed: model.changed === true
                            readonly property bool failed: model.failed === true
                            // Sent, and no checked result: a warning.
                            readonly property bool unknown: model.unknown === true
                            readonly property bool marked: (failed || unknown) && !historical
                            readonly property string outcomeTip: typeof model.outcomeTip === "string" ? model.outcomeTip : ""
                            readonly property bool current: ListView.isCurrentItem
                            readonly property bool focused: current && items.activeFocus
                            // The values after the path: "value=2 factor=0.1", "= 3" for a write.
                            readonly property string values: line.length === 0 ? ""
                                : operation === "write" && line.indexOf("=") < 0 ? "= " + line : line
                            // A read's row shows the value it brought, where the
                            // list tells it.
                            readonly property string shown: typeof model.value === "string" ? model.value : ""
                            // As it is drawn, with as many digits after the point as the device says; the whole of it is in the tooltip.
                            readonly property string drawn: typeof model.rounded === "string" && model.rounded.length > 0 ? model.rounded : shown
                            readonly property string unit: shown.length > 0 && typeof model.valueUnit === "string"
                                ? model.valueUnit : ""
                            readonly property bool old: model.old === true
                            readonly property string at: typeof model.at === "string" ? model.at : ""
                            readonly property string shownWords: unit.length > 0 ? shown + " " + unit : shown
                            // The outcome in words: the provider's, else made from the status.
                            readonly property string outcome: typeof model.outcome === "string" ? model.outcome
                                : historical ? qsTr("earlier connection")
                                : status === "Draft" ? "–"
                                : status === "Pending" ? qsTr("Sending…")
                                : status + (changed ? qsTr(", changed since") : "")
                            readonly property bool notRun: outcome === "–"
                            // A stop left it unsent (BA-5): muted and italic, never a failure.
                            readonly property bool notSent: model.notSent === true
                            // Settling in after a drop (for checks: never with reduced motion).
                            readonly property bool settling: settleIn.running
                            // Its transfer, while there are two or more (BA-5).
                            readonly property var transfer: {
                                void panel.providerRevision
                                return panel.transferOf(index)
                            }
                            width: items.width
                            height: Type.rowHeight
                            opacity: items.dragFrom === index ? 0.55 : 1
                            Accessible.role: Accessible.ListItem
                            Accessible.name: [qsTr("Item %L1").arg(item.index + 1),
                                              item.transfer ? qsTr("transfer %L1 of %L2").arg(item.transfer.index).arg(panel.transferCount) : "",
                                              qsTr("%1 %2 %3").arg(panel.kindWord(item.operation)).arg(panel.kindNoun(item.operation)).arg(item.name),
                                              item.line, item.notRun ? qsTr("not run yet")
                                                 : item.shown.length > 0 ? (item.unit.length > 0 ? item.drawn + " " + item.unit : item.drawn) : item.outcome]
                                             .filter(part => part.length > 0).join(", ")
                            // Added by the last drop or "+": the rows settle in as one
                            // block (DD-1), the slot back to "+"; nothing moves with
                            // reduced motion. Once a row: the list may make a row's
                            // item twice while it takes the new rows in, and the
                            // second would start the row's fade over.
                            Component.onCompleted: {
                                if (!panel.reducedMotion && item.index >= panel.settleFrom && Date.now() < panel.settleUntil
                                        && !panel.settled[item.index]) {
                                    panel.settled[item.index] = true
                                    ++panel.settleStarts
                                    settleIn.start()
                                }
                            }
                            ParallelAnimation {
                                id: settleIn
                                YAnimator { target: rowLine; from: 4; to: 0; duration: Motion.settle; easing.type: Easing.OutCubic }
                                OpacityAnimator { target: rowLine; from: 0; to: 1; duration: Motion.settle; easing.type: Easing.OutCubic }
                            }
                            HoverHandler { id: rowHover }
                            TapHandler {
                                // A click takes the keys to the list, as the Watchlist's
                                // does: an editor elsewhere (the "+" field) commits.
                                onTapped: {
                                    items.currentIndex = item.index
                                    panel.batch.select(item.index)
                                    items.forceActiveFocus(Qt.MouseFocusReason)
                                }
                            }
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: eventPoint => panel.openRowMenu(item.index, item, eventPoint.position.x, eventPoint.position.y)
                            }
                            // Dragged by the mouse to another place (touch keeps
                            // scrolling the list): one move on release.
                            DragHandler {
                                id: rowDrag
                                objectName: "batchRowDrag"
                                target: null
                                xAxis.enabled: false
                                acceptedDevices: PointerDevice.Mouse | PointerDevice.Stylus
                                // Never from an item: a window's button over this row keeps its press.
                                grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
                                enabled: panel.canReorder
                                onActiveChanged: {
                                    if (active) {
                                        items.dragFrom = item.index
                                        items.dragSlot = -1
                                        items.currentIndex = item.index
                                        return
                                    }
                                    const from = items.dragFrom, slot = items.dragSlot
                                    items.dragFrom = -1
                                    items.dragSlot = -1
                                    if (from >= 0 && slot >= 0 && slot !== from && slot !== from + 1)
                                        panel.moveItem(from, slot > from ? slot - 1 : slot)
                                }
                                onCentroidChanged: {
                                    if (!active || items.dragFrom < 0)
                                        return
                                    const at = item.mapToItem(items.contentItem, centroid.position.x, centroid.position.y)
                                    items.dragSlot = panel.slotAt(at.y)
                                }
                                onCanceled: {
                                    items.dragFrom = -1
                                    items.dragSlot = -1
                                }
                            }
                            // The fill: stripes, hover, and the current item's
                            // selection - active while the list has the keys.
                            Rectangle {
                                objectName: "batchRowFill"
                                anchors.fill: parent
                                color: item.current ? (items.activeFocus ? Theme.stateSelected : Theme.stateSelectedInactive)
                                     : rowHover.hovered ? Theme.stateHover
                                     : item.index % 2 === 1 ? Theme.surfaceAlternate : "transparent"
                            }
                            Rectangle {
                                objectName: "batchRowFocusRing"
                                anchors.fill: parent
                                color: "transparent"
                                border.width: 2
                                border.color: Theme.focusRing
                                visible: item.focused
                                Accessible.ignored: true
                            }
                            // Not anchored: its y and opacity settle a new row in.
                            // Its cells stand at the panel's columns (listColumnX),
                            // in the user's order.
                            Item {
                                id: rowLine
                                x: 0
                                y: 0
                                width: parent.width
                                height: parent.height
                                Label {
                                    objectName: "batchRowNumber"
                                    x: panel.listColumnX.number
                                    width: listParts.number
                                    height: parent.height
                                    verticalAlignment: Text.AlignVCenter
                                    textFormat: Text.PlainText
                                    text: item.index + 1
                                    font.family: Type.fixedFamily
                                    font.pointSize: Type.caption
                                    color: item.current ? Theme.selectedForeground : Theme.textMuted
                                    horizontalAlignment: Text.AlignRight
                                }
                                // The glyph and the verb: what the item does; a
                                // narrowed column cuts the verb, never the glyph.
                                Row {
                                    objectName: "batchRowKind"
                                    readonly property string text: panel.kindWord(item.operation)
                                    x: panel.listColumnX.operation
                                    width: panel.operationWidth
                                    height: parent.height
                                    spacing: Type.tight
                                    KindIcon {
                                        id: rowGlyph
                                        objectName: "batchRowGlyph"
                                        anchors.verticalCenter: parent.verticalCenter
                                        kind: panel.kindGlyph(item.operation)
                                        color: item.current ? Theme.selectedForeground : Theme.textSecondary
                                    }
                                    Label {
                                        objectName: "batchRowVerb"
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.min(implicitWidth, Math.max(0, panel.operationWidth - rowGlyph.width - Type.tight))
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        text: panel.kindWord(item.operation)
                                        font.pointSize: Type.caption
                                        color: item.current ? Theme.selectedForeground : Theme.textSecondary
                                    }
                                }
                                // The path in the one path label (the review's
                                // 14.3): its groups muted and its leaf bright,
                                // whole segments dropping under "…"; then its
                                // values, fixed and quieter. The cell gives way
                                // (PL-1, design §5): the values elide first, down
                                // to Type.nameFloor; then the path drops whole
                                // segments beside them; when even "…/leaf" would
                                // not fit beside that floor the values hide
                                // (whole in the tooltip and the pane) and the path
                                // takes the cell back; last, the leaf elides. The
                                // row's … and × keep their place hovered or not,
                                // so nothing here depends on them.
                                Item {
                                    id: lineBox
                                    objectName: "batchRowName"
                                    readonly property string text: item.name + (item.values.length > 0 ? " " + item.values : "")
                                    readonly property bool truncated: pathLabel.elided || valuesLabel.truncated
                                                                      || (item.values.length > 0 && !valuesShown)
                                    // The values' least room, and the path's beside it.
                                    readonly property real valuesFloor: item.values.length === 0 ? 0
                                        : Math.min(Math.ceil(valuesLabel.implicitWidth), Type.nameFloor)
                                    readonly property real pathRoom: item.values.length === 0 ? width
                                        : width - Type.groupSpacing - valuesFloor
                                    readonly property bool valuesShown: item.values.length > 0
                                        && pathRoom + pathLabel.tolerance >= pathLabel.shortestWidth
                                    x: panel.listColumnX.item
                                    width: panel.itemWidth
                                    height: parent.height
                                    PathLabel {
                                        id: pathLabel
                                        objectName: "batchRowPath"
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: parent.height
                                        path: item.name
                                        font: panel.font
                                        prefixColor: item.current ? Theme.selectedForeground : Theme.textMuted
                                        leafColor: item.current ? Theme.selectedForeground
                                                 : item.historical ? Theme.textMuted : Theme.textPrimary
                                        toolTipEnabled: false
                                        // The room it has: all of it, less the values' floor while they show.
                                        width: Math.max(0, lineBox.valuesShown ? lineBox.pathRoom : lineBox.width)
                                    }
                                    Label {
                                        id: valuesLabel
                                        objectName: "batchRowValues"
                                        visible: lineBox.valuesShown
                                        anchors.verticalCenter: parent.verticalCenter
                                        // After the path as it is shown: a dropped segment's room is theirs.
                                        x: pathLabel.usedWidth + Type.groupSpacing
                                        width: Math.max(0, lineBox.width - x)
                                        textFormat: Text.PlainText
                                        text: item.values
                                        font.family: Type.fixedFamily
                                        color: item.current ? Theme.selectedForeground
                                             : item.historical ? Theme.textMuted : Theme.textSecondary
                                        // Cut only past the path's tolerance, by the same rule.
                                        elide: implicitWidth > width + pathLabel.tolerance ? Text.ElideRight : Text.ElideNone
                                    }
                                    HoverHandler { id: lineHover }
                                    PlainToolTip {
                                        visible: lineHover.hovered && lineBox.truncated
                                        text: lineBox.text
                                        delay: 700
                                    }
                                }
                                // The outcome, right-aligned in its column: "–"
                                // before a run, a failure with the glyph and in the
                                // error colour, changed since italic and muted.
                                Item {
                                    objectName: "batchRowOutcomeCell"
                                    x: panel.listColumnX.outcome
                                    width: panel.outcomeColumn
                                    height: parent.height
                                    HoverHandler { id: outcomeHover }
                                    PlainToolTip {
                                        delay: 700
                                        visible: outcomeHover.hovered && text.length > 0
                                        text: item.shown.length === 0 ? item.outcomeTip
                                            : item.old ? qsTr("%1 · read %2; the device may have changed since.")
                                                             .arg(item.shownWords).arg(item.at)
                                            : qsTr("%1 · read %2").arg(item.shownWords).arg(item.at)
                                    }
                                    Row {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: Type.tight
                                        ErrorGlyph {
                                            objectName: "batchRowFailed"
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: item.marked
                                            color: item.unknown ? Theme.warning : Theme.error
                                        }
                                        Label {
                                            id: outcomeText
                                            objectName: "batchRowOutcome"
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: Text.PlainText
                                            readonly property bool valued: item.shown.length > 0
                                            text: valued ? item.drawn : item.outcome
                                            font.pointSize: Type.caption
                                            font.family: valued ? Type.fixedFamily : panel.font.family
                                            font.italic: (item.changed && !item.notRun) || item.notSent || (valued && item.old)
                                            color: item.unknown && !item.historical ? Theme.warning
                                                 : item.failed && !item.historical ? Theme.error
                                                 : item.current ? Theme.selectedForeground
                                                 : valued ? (item.old ? Theme.textMuted : Theme.textPrimary)
                                                 : item.notRun || item.changed || item.historical || item.notSent ? Theme.textMuted
                                                 : Theme.textSecondary
                                            horizontalAlignment: Text.AlignRight
                                            elide: Text.ElideRight
                                            // Beside it: the failure's glyph, or the value's unit.
                                            readonly property real beside: item.marked ? Math.round(Type.bodyPixels * 0.9) + Type.tight
                                                : unitText.visible ? unitText.implicitWidth + Type.tight : 0
                                            readonly property real wanted: (valued ? Math.min(implicitWidth, Type.bodyPixels * 9 - beside)
                                                                                   : implicitWidth) + beside
                                            width: Math.min(implicitWidth, wanted - beside, panel.outcomeColumn - beside)
                                            onWantedChanged: panel.noteOutcome(wanted)
                                            Component.onCompleted: panel.noteOutcome(wanted)
                                        }
                                        Label {
                                            id: unitText
                                            objectName: "batchRowUnit"
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: item.unit.length > 0
                                            textFormat: Text.PlainText
                                            text: item.unit
                                            font: outcomeText.font
                                            color: item.current ? Theme.selectedForeground : Theme.textSecondary
                                        }
                                    }
                                }
                                // On the hovered or the current row: its menu and
                                // Remove. Their place is kept, so nothing moves.
                                Row {
                                    x: panel.listColumnX.actions
                                    width: panel.actionsWidth
                                    height: parent.height
                                    ToolButton {
                                        id: rowMore
                                        objectName: "batchRowMenuButton"
                                        property int batchRowIndex: item.index
                                        visible: rowHover.hovered || item.current
                                        text: "…"
                                        focusPolicy: Qt.NoFocus
                                        padding: 0
                                        implicitWidth: Type.rowHeight
                                        implicitHeight: Type.rowHeight
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 700
                                        ToolTip.text: qsTr("Item %L1: execute from here, move, read or write, remove (Shift+F10)").arg(item.index + 1)
                                        Accessible.name: qsTr("Menu of item %L1").arg(item.index + 1)
                                        onClicked: panel.openRowMenu(item.index, rowMore)
                                    }
                                    ToolButton {
                                        objectName: "removeBatchButton"
                                        property int batchRowIndex: item.index
                                        visible: rowHover.hovered || item.current
                                        text: "×"
                                        focusPolicy: Qt.NoFocus
                                        padding: 0
                                        implicitWidth: Type.rowHeight
                                        implicitHeight: Type.rowHeight
                                        enabled: !panel.batchBusy && !panel.pending
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 700
                                        ToolTip.text: qsTr("Remove item %L1 (Delete)").arg(item.index + 1)
                                        Accessible.name: qsTr("Remove item %L1").arg(item.index + 1)
                                        onClicked: panel.batch.remove(item.index)
                                    }
                                }
                            }
                        }
                        ScrollBar.vertical: ScrollBar {}
                    }
                    // Adding by name or path (BA-1), where the provider can,
                    // directly under the last item: "+" in the number column,
                    // the words under the Operation column.
                    BatchAddRow {
                        id: batchAdd
                        visible: !!panel.batch && panel.batch.canAdd
                        provider: panel.provider
                        batch: panel.batch
                        Layout.fillWidth: true
                        plusX: Type.padding
                        plusWidth: listParts.number
                        plusAlignment: Text.AlignRight
                        textX: panel.kindX
                        reducedMotion: panel.reducedMotion
                        // The landing slot while a drag hovers the Batch (DD-1).
                        landing: batchDrop.containsDrag && (batchDrop.plan !== null || batchDrop.count > 0)
                        landingWhere: batchDrop.landingWhere
                        landingParts: batchDrop.landingParts
                        landingRefusal: batchDrop.refused ? (batchDrop.plan.refusal || "") : ""
                        landingDetail: batchDrop.plan ? (batchDrop.refused ? batchDrop.plan.refusal || "" : batchDrop.plan.words || "")
                                                      : batchDrop.dropWords
                        onAdding: panel.armSettle()
                        onAddedWith: result => {
                            panel.tell(result.notice || "", result.serial || 0, result.refused === true,
                                       result.calls || [], batchAdd.lastMixed, result.allow === true)
                            // The new item is the current one, in view; the
                            // keys stay in the row for the next.
                            if (!batchAdd.lastRefused)
                                Qt.callLater(() => {
                                    items.currentIndex = items.count - 1
                                    items.positionViewAtEnd()
                                })
                        }
                        onLeaveUp: {
                            items.forceActiveFocus()
                            if (items.count > 0)
                                items.currentIndex = items.count - 1
                        }
                    }
                    // What the last addition, drop or copy did, in words, with
                    // its Undo; after a mixed group "Keep only the reads", and
                    // "Allow changes" when changes off left something out. A
                    // refusal with the glyph, in the error colour.
                    RowLayout {
                        id: batchNoticeRow
                        objectName: "batchAddNoticeRow"
                        visible: batchAdd.visible && batchNotice.text.length > 0
                        Layout.fillWidth: true
                        Layout.topMargin: Type.tight
                        Layout.leftMargin: panel.kindX
                        Layout.rightMargin: Type.padding
                        spacing: Type.tight
                        ErrorGlyph {
                            objectName: "batchAddNoticeGlyph"
                            visible: panel.noticeRefused
                        }
                        // The words, then the links; a link that has no room
                        // goes to the next line, never over the words.
                        Flow {
                            id: noticeFlow
                            Layout.fillWidth: true
                            spacing: Type.tight
                            UndoNotice {
                                id: batchNotice
                                objectName: "batchAddNotice"
                                width: Math.min(implicitWidth, noticeFlow.width)
                                history: panel.batch ? panel.batch.history : null
                                kinds: ["batch.items"]
                                color: panel.noticeRefused ? Theme.error : Theme.textSecondary
                                onMessageChanged: if (message !== panel.noticeSaid) { panel.noticeCalls = []; panel.noticeAllow = false }
                            }
                            Row {
                                visible: panel.noticeCalls.length > 0 && panel.noticeMixed
                                spacing: Type.tight
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "·"
                                    color: Theme.textMuted
                                    font.pointSize: Type.caption
                                    Accessible.ignored: true
                                }
                                // One click where crossing out each Command would take several (DD-2).
                                LinkButton {
                                    id: keepReads
                                    objectName: "batchKeepReads"
                                    visible: panel.noticeCalls.length > 0 && panel.noticeMixed
                                    text: qsTr("Keep only the reads")
                                    font.pointSize: Type.caption
                                    enabled: !panel.pending && !panel.batchBusy
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 700
                                    ToolTip.text: qsTr("Remove this addition's Commands and Services. Ctrl+Z puts them back.")
                                    onClicked: panel.keepOnlyReads()
                                }
                            }
                            Row {
                                visible: panel.noticeAllow && !!panel.batch && !panel.batch.allowMutations
                                spacing: Type.tight
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "·"
                                    color: Theme.textMuted
                                    font.pointSize: Type.caption
                                    Accessible.ignored: true
                                }
                                LinkButton {
                                    id: allowChanges
                                    objectName: "batchAllowChanges"
                                    visible: panel.noticeAllow && !!panel.batch && !panel.batch.allowMutations
                                    text: qsTr("Allow changes")
                                    font.pointSize: Type.caption
                                    onClicked: panel.batch.allowMutations = true
                                }
                            }
                        }
                    }
                    // The room under the list stays empty; nothing is pinned
                    // to the bottom.
                    Item { Layout.fillWidth: true; Layout.fillHeight: true }
                }
                // Paths dropped from the Device tree or the Watchlist join
                // the Batch as the "+" row adds them, at their initial values
                // (BA-4c). Over the whole list column, so the pane keeps its size.
                DropArea {
                    id: batchDrop
                    objectName: "batchDrop"
                    anchors.fill: parent
                    keys: ["application/x-telemetry-paths"]
                    property int count: 0
                    // A drop from the Device tree: the provider's plan for
                    // what was picked (section 16), its words on the frame;
                    // a refusal explained, then refused.
                    property var plan: null
                    readonly property bool refused: !!plan && plan.status !== "ok"
                    // The landing slot's words (DD-1): where - "items 3-29" -
                    // and how many by kind, the Commands and Services apart.
                    readonly property string landingWhere: {
                        if (plan && !refused && typeof plan.where === "string")
                            return plan.where
                        const first = panel.batchCount + 1
                        return !plan && count > 0 ? (count === 1 ? qsTr("item %L1").arg(first)
                                                                 : qsTr("items %L1-%L2").arg(first).arg(first + count - 1)) : ""
                    }
                    readonly property var landingParts: {
                        if (!plan || refused)
                            return !plan && count > 0 ? [{ text: count === 1 ? qsTr("1 item") : qsTr("%L1 items").arg(count), kind: "" }] : []
                        const kinds = plan.kinds || {}
                        const parts = []
                        if (kinds.reads > 0)
                            parts.push({ text: kinds.reads === 1 ? qsTr("1 read") : qsTr("%L1 reads").arg(kinds.reads), kind: "" })
                        if (kinds.writes > 0)
                            parts.push({ text: kinds.writes === 1 ? qsTr("1 write") : qsTr("%L1 writes").arg(kinds.writes), kind: "" })
                        if (kinds.commands > 0)
                            parts.push({ text: kinds.commands === 1 ? qsTr("1 Command") : qsTr("%L1 Commands").arg(kinds.commands), kind: "command" })
                        if (kinds.services > 0)
                            parts.push({ text: kinds.services === 1 ? qsTr("1 Service") : qsTr("%L1 Services").arg(kinds.services), kind: "service" })
                        return parts
                    }
                    readonly property string dropWords: plan ? (refused ? plan.refusal : plan.words)
                        : count === 1 ? qsTr("Drop to add 1 item to the Batch")
                        : qsTr("Drop to add %L1 items to the Batch").arg(count)
                    function payloadOf(event) {
                        let payload = null
                        try { payload = JSON.parse(event.getDataAsString("application/x-telemetry-paths")) } catch (e) {}
                        return payload && payload.from !== "batch" ? payload : null
                    }
                    function pathsOf(event) {
                        const payload = payloadOf(event)
                        if (!payload || !Array.isArray(payload.paths))
                            return []
                        return payload.paths.filter((path, at) => typeof path === "string" && path.length > 0
                                                                 && payload.paths.indexOf(path) === at)
                    }
                    onEntered: drag => {
                        const payload = payloadOf(drag)
                        if (payload && Array.isArray(payload.items) && panel.drops) {
                            plan = panel.drops.plan(payload.items, "batch")
                            return
                        }
                        const paths = pathsOf(drag)
                        if (paths.length === 0 || !batchAdd.visible || !batchAdd.enabled) {
                            drag.accepted = false
                            return
                        }
                        count = panel.batch ? Math.max(panel.batch.itemCount(paths), 0) || paths.length : paths.length
                    }
                    onExited: { count = 0; plan = null }
                    onDropped: drop => {
                        const payload = payloadOf(drop)
                        const refused = batchDrop.refused
                        const planned = batchDrop.plan !== null
                        const why = planned && refused ? batchDrop.plan.refusal || "" : ""
                        const allow = planned && refused && batchDrop.plan.allow === true
                        count = 0
                        plan = null
                        if (planned) {
                            // A refusal stays said after the release (no silent
                            // failure); the badge's ghost returns (DD-1).
                            if (refused) {
                                if (why.length > 0)
                                    panel.tell(why, 0, true, [], false, allow)
                                DropGhost.refused(batchDrop, batchDrop.Window.window, drop.x, drop.y, payload, panel.reducedMotion)
                                return
                            }
                            panel.armSettle()
                            if (panel.dropItems(payload.items))
                                drop.acceptProposedAction()
                            return
                        }
                        panel.armSettle()
                        if (panel.dropPaths(pathsOf(drop)))
                            drop.acceptProposedAction()
                    }
                    Rectangle {
                        objectName: "batchDropFrame"
                        anchors.fill: parent
                        visible: batchDrop.containsDrag
                        color: "transparent"
                        border.width: 2
                        border.color: batchDrop.refused ? Theme.error : Theme.focusRing
                        // Its words stand in the "+" row's landing slot; a host
                        // without one keeps them centred here.
                        Row {
                            visible: !batchAdd.visible
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: Type.padding
                            spacing: Type.tight
                            ErrorGlyph {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: batchDrop.refused
                            }
                            Label {
                                objectName: "batchDropText"
                                width: Math.min(implicitWidth, batchDrop.width - Type.padding * 4)
                                wrapMode: Text.Wrap
                                text: batchDrop.plan ? (batchDrop.refused ? batchDrop.plan.refusal : batchDrop.plan.words)
                                    : batchDrop.count === 1 ? qsTr("Drop to add 1 item to the Batch")
                                    : qsTr("Drop to add %L1 items to the Batch").arg(batchDrop.count)
                                color: batchDrop.refused ? Theme.error : Theme.textPrimary
                                padding: Type.tight
                                background: Rectangle { color: Theme.surface; radius: Type.radius }
                            }
                        }
                    }
                }
            }
            // The selected item, as Details shows an endpoint (§1-§7), with
            // "Item 3 · " before line 2, the Batch's status words and no
            // progress line of its own: the Batch's run is one.
            // A list that names no item object (BatchList.item is null) has no
            // pane: the list takes the room.
            Loader {
                id: itemLoader
                active: !!panel.batch && !!panel.batch.item
                visible: active
                SplitView.fillWidth: batchSplit.sideBySide
                SplitView.fillHeight: !batchSplit.sideBySide
                SplitView.minimumWidth: batchSplit.sideBySide ? 220 : 0
                SplitView.minimumHeight: batchSplit.sideBySide ? 0 : Type.rowHeight * 6
                sourceComponent: itemPaneComponent
            }
            Component {
              id: itemPaneComponent
              EndpointPanel {
                id: itemPane
                objectName: "batchItemPane"
                anchors.fill: parent
                // The Batch pane's columns are its own (CO-1).
                columnsKey: "batch.item"
                progressShown: false
                reducedMotion: panel.reducedMotion
                // What was opened in each item's values stays open for as long as
                // this panel exists: moving, running, removing and undoing an
                // item, or collapsing the Batch in its dock, forget nothing.
                foldMemory: batchFolds
                foldScope: items.currentItem && items.currentItem.model && items.currentItem.model.uid !== undefined
                           ? "item:" + items.currentItem.model.uid : ""
                readonly property var item: panel.batch ? panel.batch.item : null
                details: item
                // "Item 33 · Transfer 2 of 3, done 14:02:11.231 · ": its transfer
                // and that transfer's time, so the values sharing an instant show (BA-5).
                readonly property var transfer: {
                    void panel.providerRevision
                    return item && item.item > 0 ? panel.transferOf(item.item - 1) : null
                }
                infoPrefix: !item || item.item <= 0 ? ""
                    : transfer ? qsTr("Item %L1 · Transfer %L2 of %L3, %4 · ").arg(item.item).arg(transfer.index)
                                     .arg(panel.transferCount).arg(transfer.stateText)
                    : qsTr("Item %L1 · ").arg(item.item)
                infoItem: !item || item.item <= 0 ? ""
                    : transfer ? qsTr("%L1\nTransfer %L2 of %L3, %4").arg(item.item).arg(transfer.index)
                                     .arg(panel.transferCount).arg(transfer.stateText)
                    : qsTr("%L1").arg(item.item)
                emptyText: qsTr("Choose an item to see its values here.")
                contextHelp: item && item.serviceSelected
                    ? qsTr("Request values start at the device's defaults where it declares them, else at zero. Execute Batch calls it with the other items, in order.")
                    : item && item.commandSelected
                    ? qsTr("Arguments start at the device's defaults where it declares them, else at zero. Execute Batch runs it with the other items, in order.")
                    : qsTr("Execute Batch reads or writes it with the other items, in order.")
                // A read refuses nothing while changes are off; a write, a
                // Command and a Service say why their values stay values.
                refusalText: !item || item.item === 0 || item.historical || item.allowMutations
                    || item.operation === "read" ? ""
                    : item.operation === "write" ? qsTr("Changes are off. Allow changes to write this Field.")
                    : item.serviceSelected ? qsTr("Changes are off. Allow changes to call this Service.")
                    : qsTr("Changes are off. Allow changes to execute this Command.")
                // Read | Write for a Field that can be both; no Read, Execute
                // or Call of Details': Execute Batch runs the item. An item of
                // an earlier connection keeps the switch in its place, grey.
                actionsComponent: item && (item.switchable || item.historical && item.selectionInfo.switchable === true)
                    ? readWrite : noActions
                Component {
                    id: noActions
                    Item {}
                }
                Component {
                    id: readWrite
                    RowLayout {
                        objectName: "batchReadWrite"
                        spacing: 0
                        Button {
                            objectName: "batchReadButton"
                            text: qsTr("Read")
                            checkable: true
                            checked: itemPane.item.operation === "read"
                            enabled: itemPane.item.switchable && !itemPane.item.busy
                            Layout.preferredHeight: Type.controlHeight
                            onClicked: { itemPane.item.setOperation("read"); checked = Qt.binding(function() { return itemPane.item.operation === "read" }) }
                            ToolTip.visible: hovered; ToolTip.delay: 700
                            ToolTip.text: qsTr("Read %1").arg(itemPane.item.selection)
                            Accessible.name: qsTr("Read %1").arg(itemPane.item.selection)
                        }
                        Button {
                            objectName: "batchWriteButton"
                            text: qsTr("Write")
                            checkable: true
                            checked: itemPane.item.operation === "write"
                            enabled: itemPane.item.switchable && !itemPane.item.busy && itemPane.item.allowMutations
                            Layout.preferredHeight: Type.controlHeight
                            onClicked: { itemPane.item.setOperation("write"); checked = Qt.binding(function() { return itemPane.item.operation === "write" }) }
                            ToolTip.visible: hovered; ToolTip.delay: 700
                            ToolTip.text: itemPane.item.allowMutations
                                ? qsTr("Write %1: starts from the last value read").arg(itemPane.item.selection)
                                : qsTr("Changes are off: allow changes to write %1.").arg(itemPane.item.selection)
                            Accessible.name: qsTr("Write %1").arg(itemPane.item.selection)
                        }
                    }
                }
              }
            }
        }
    }
    // The run under way: one line over the top padding, no height of its own.
    ProgressLine {
        objectName: "batchProgress"
        x: 0
        y: 0
        z: 2
        width: panel.width
        running: panel.pending
        reducedMotion: panel.reducedMotion
        description: panel.statusText
        // Two transfers or more: it fills by the transfers done (BA-5).
        progress: {
            if (panel.transferCount < 2 || !panel.pending)
                return -1
            const done = panel.transfers.filter(transfer => transfer.state === "done" || transfer.state === "stopped").length
            return done / panel.transferCount
        }
    }
    // The rows a drop or the "+" row is about to add settle in (DD-1): those
    // made from the count now on, for a moment.
    property int settleFrom: 1 << 30
    property double settleUntil: 0
    // How many rows have settled in so far (for checks).
    property int settleStarts: 0
    // The rows of this addition that have started settling, by index.
    property var settled: ({})
    function armSettle() {
        settleFrom = batchCount
        settleUntil = Date.now() + 600
        settled = {}
    }
    // The gap a dragged item would drop into, from a y in the list's
    // content: before the row under it, or after it past its middle. The
    // section headers (BA-5) take room of their own.
    function slotAt(y) {
        let row = items.indexAt(items.width / 2, y)
        if (row < 0) {
            // On a header, or past the last item.
            const below = items.indexAt(items.width / 2, y + Type.rowHeight)
            return below >= 0 ? below : y <= 0 ? 0 : items.count
        }
        const shown = items.itemAtIndex(row)
        return shown && y > shown.y + shown.height / 2 ? row + 1 : row
    }
    // The y of the gap before row, in the list's content.
    function slotY(slot, height) {
        void height
        if (slot < 0)
            return 0
        const shown = items.itemAtIndex(Math.min(slot, items.count - 1))
        if (!shown)
            return slot * Type.rowHeight
        return slot >= items.count ? shown.y + shown.height : shown.y
    }
    // "Execute from item 40" and "Execute from here" (BA-5).
    function canExecuteFrom(row, revision) {
        void revision
        return row >= 0 && !pending && !!batch && batch.canExecuteFrom(row)
    }
    function executeFrom(row) {
        if (!canExecuteFrom(row, providerRevision))
            return false
        tell("", 0, false)
        return wayOn.send(row)
    }
    // The resume link and the row menu's "Execute from here": when the range holds items that may have run (a reply
    // lost) or that the device checked done, or a Command that the device wants a person asked about, it asks first, naming them.
    function executeFromAfterAsking(row) {
        if (!canExecuteFrom(row, providerRevision))
            return false
        const asked = wayOn.question(row)
        if (!asked)
            return executeFrom(row)
        repeatDialog.askFrom(row, asked)
        return false
    }
    // Paths dropped on the list, added as the "+" row adds them; said on its
    // notice line.
    // Rows picked in the Device tree (section 16): one item per Field under
    // them at any depth, a Command or a Service only when picked by itself,
    // all or none, as one step.
    function dropItems(dropped) {
        if (!Array.isArray(dropped) || dropped.length === 0 || !drops)
            return false
        const result = drops.drop(dropped, "batch")
        const ok = result.status === "ok" && result.added > 0
        batchAdd.lastRefused = !ok
        const kinds = result.kinds || {}
        const calls = ok && result.calls && result.calls.length > 0 ? Array.from(result.calls) : []
        tell(result.message || result.refusal || "", ok ? result.serial || 0 : 0, !ok, calls,
             calls.length > 0 && (kinds.reads || 0) + (kinds.writes || 0) > 0, result.allow === true)
        if (ok)
            Qt.callLater(() => {
                expanded.checked = true
                items.currentIndex = items.count - 1
                items.positionViewAtEnd()
            })
        return ok
    }
    function dropPaths(paths) {
        if (paths.length === 0 || !batch || !batch.canAdd)
            return false
        const result = batchAdd.adapter.add(paths)
        if (!result)
            return false
        tell(result.notice || "", result.serial || 0, result.refused === true, result.calls || [], batchAdd.lastMixed,
             result.allow === true)
        if (result.clear)
            Qt.callLater(() => {
                expanded.checked = true
                items.currentIndex = items.count - 1
                items.positionViewAtEnd()
            })
        return result.clear === true
    }
    // What the notice says and offers: the step to undo, a refusal, the
    // last addition's Commands and Services (Keep only the reads), whether
    // changes off left something out (Allow changes).
    property bool noticeRefused: false
    property var noticeCalls: []
    property bool noticeMixed: false
    property bool noticeAllow: false
    property string noticeSaid: ""
    function tell(words, serial, refused, calls, mixed, allow) {
        noticeSaid = words
        noticeRefused = refused === true
        noticeCalls = calls && calls.length > 0 ? Array.from(calls) : []
        noticeMixed = mixed === true
        noticeAllow = allow === true
        batchNotice.say(words, serial || 0)
    }
    // "Keep only the reads": the last addition's Commands and Services out,
    // in one step to undo.
    function keepOnlyReads() {
        if (noticeCalls.length === 0 || !batch)
            return false
        const result = batch.removeItems(noticeCalls, "")
        if (!result || result.status !== "ok")
            return false
        tell(result.removed === 1 ? qsTr("Removed 1 Command or Service; the reads stay")
                                  : qsTr("Removed %L1 Commands and Services; the reads stay").arg(result.removed),
             result.serial || 0, false)
        return true
    }
    // Ctrl+C: the item at row in the "+" row's own form, or every item (row
    // -1), one per line.
    function copyItems(row) {
        if (!batch || !batch.items || items.count === 0)
            return false
        // The provider's lines, every item's; a host's own list, the rows made.
        const listed = batch.lines()
        const all = listed.length > 0 ? listed : null
        const lines = []
        const first = row < 0 ? 0 : row
        const last = row < 0 ? items.count - 1 : row
        for (let at = first; at <= last && at >= 0; ++at) {
            const shown = all ? null : items.itemAtIndex(at)
            if (all && at < all.length)
                lines.push(all[at])
            else if (shown)
                lines.push(lineOf(shown.name, shown.operation, shown.line))
        }
        if (lines.length === 0)
            return false
        Clipboard.setText(lines.join("\n"))
        tell(lines.length === 1 ? qsTr("Copied %1").arg(lines[0]) : qsTr("Copied %L1 items").arg(lines.length), 0, false)
        return true
    }
    // An item dragged from one place to another (BA-4c): one step where the
    // provider moves to a place, else one place at a time.
    function moveItem(from, to) {
        if (from === to || from < 0 || to < 0 || !batch || pending || batchBusy)
            return false
        if (!batch.moveTo(from, to))
            return false
        items.currentIndex = to
        batch.select(to)
        return true
    }
    // The current item one place up or down (Alt+Up, Alt+Down, the menu).
    function moveCurrent(delta) {
        const at = items.currentIndex
        if (at < 0 || !batch || pending || !batch.move(at, delta))
            return false
        items.currentIndex = at + delta
        batch.select(at + delta)
        return true
    }
    // A copy of the item at row right below it, current (BA-7): add a Field,
    // duplicate it and make the first a write - a write and its read-back.
    function duplicateItem(row) {
        if (row < 0 || !batch)
            return false
        const result = batch.duplicate(row)
        const ok = result.status === "ok"
        tell(result.message || "", ok ? result.serial || 0 : 0, !ok)
        if (ok) {
            items.currentIndex = row + 1
            batch.select(row + 1)
        }
        return ok
    }
    // The item's path, as every window copies one (NT-1).
    function copyPath(row) {
        const shown = row >= 0 ? items.itemAtIndex(row) : null
        if (!shown || typeof shown.name !== "string" || shown.name.length === 0)
            return false
        Clipboard.setText(shown.name)
        return true
    }
    // The row's menu, on the row it was opened for, which becomes the current one.
    function openRowMenu(row, at, x, y) {
        if (row < 0)
            return
        items.currentIndex = row
        if (batch)
            batch.select(row)
        rowMenu.row = row
        rowMenu.openAt(at || items, x, y)
    }
    RowMenu {
        id: rowMenu
        objectName: "batchRowMenu"
        property int row: -1
        readonly property var detail: panel.batch ? panel.batch.item : null
        readonly property bool idle: !panel.batchBusy && !panel.pending
        MenuItem {
            objectName: "batchMenuMoveUp"
            text: qsTr("Move up") + "\t" + qsTr("Alt+Up")
            enabled: rowMenu.idle && rowMenu.row > 0
            onTriggered: panel.moveCurrent(-1)
        }
        MenuItem {
            objectName: "batchMenuMoveDown"
            text: qsTr("Move down") + "\t" + qsTr("Alt+Down")
            enabled: rowMenu.idle && rowMenu.row >= 0 && rowMenu.row + 1 < panel.batchCount
            onTriggered: panel.moveCurrent(1)
        }
        // A copy right below (BA-7); offered whenever the Batch can take one,
        // and a refusal says why on the notice line.
        MenuItem {
            objectName: "batchMenuDuplicate"
            text: qsTr("Duplicate") + "\t" + qsTr("Ctrl+D")
            enabled: rowMenu.idle && rowMenu.row >= 0
            onTriggered: panel.duplicateItem(rowMenu.row)
        }
        RowMenuSeparator {}
        // This item to the end, in transfers made afresh (BA-5): what a
        // stopped run's "Execute from item 40" does, from any item.
        MenuItem {
            objectName: "batchMenuExecuteFrom"
            text: qsTr("Execute from here")
            enabled: rowMenu.idle && panel.canExecuteFrom(rowMenu.row, panel.providerRevision)
            onTriggered: panel.executeFromAfterAsking(rowMenu.row)
        }
        RowMenuSeparator {}
        // Read | Write, as the switch in the item's pane: each offered when
        // it changes the item.
        MenuItem {
            objectName: "batchMenuRead"
            text: qsTr("Make it a read")
            enabled: !!rowMenu.detail && rowMenu.detail.switchable === true && !rowMenu.detail.busy
                     && rowMenu.detail.operation === "write"
            onTriggered: rowMenu.detail.setOperation("read")
        }
        MenuItem {
            objectName: "batchMenuWrite"
            text: qsTr("Make it a write")
            enabled: !!rowMenu.detail && rowMenu.detail.switchable === true && !rowMenu.detail.busy
                     && rowMenu.detail.allowMutations === true && rowMenu.detail.operation === "read"
            onTriggered: rowMenu.detail.setOperation("write")
        }
        RowMenuSeparator {}
        MenuItem {
            objectName: "batchMenuCopy"
            text: qsTr("Copy") + "\t" + qsTr("Ctrl+C")
            enabled: rowMenu.row >= 0
            onTriggered: panel.copyItems(rowMenu.row)
        }
        MenuItem {
            objectName: "batchMenuCopyPath"
            text: qsTr("Copy path") + "\t" + qsTr("Alt+Shift+C")
            enabled: rowMenu.row >= 0
            onTriggered: panel.copyPath(rowMenu.row)
        }
        MenuItem {
            objectName: "batchMenuCopyAll"
            text: qsTr("Copy all items") + "\t" + qsTr("Ctrl+Shift+C")
            enabled: panel.batchCount > 0
            onTriggered: panel.copyItems(-1)
        }
        RowMenuSeparator {}
        MenuItem {
            objectName: "batchMenuRemove"
            text: qsTr("Remove") + "\t" + qsTr("Delete")
            enabled: rowMenu.idle && rowMenu.row >= 0
            onTriggered: if (panel.batch) panel.batch.remove(rowMenu.row)
        }
    }
    // Opened on an item, which stands elsewhere by now or nowhere.
    Connections {
        target: rowMenu.visible && panel.batch ? panel.batch.items : null
        function onRowsMoved() { rowMenu.close() }
        function onRowsInserted() { rowMenu.close() }
        function onRowsRemoved() { rowMenu.close() }
        function onModelReset() { rowMenu.close() }
    }
    Connections {
        target: panel.batch
        function onChanged() {
            ++panel.providerRevision
            // The Batch changed under the row: what Enter would do may too.
            if (batchAdd.editing)
                batchAdd.recheck()
            // The provider chose the current item (a stopped run's refused
            // item, BA-5): the list follows, in view, so the pane and its
            // folds are that item's.
            const chosen = panel.batch ? panel.batch.selection : -1
            const stopped = panel.resumeFrom > 0 && panel.resumeFrom !== panel.resumeShown
            panel.resumeShown = panel.resumeFrom
            if (chosen >= 0 && chosen < items.count && (chosen !== items.currentIndex || stopped)) {
                items.currentIndex = chosen
                items.positionViewAtIndex(chosen, ListView.Contain)
            }
        }
    }
    // The stop last brought into view (its "Execute from" item).
    property int resumeShown: 0
    // "Run the Batch on Pump 3?", with what the device says of the Commands in it, and with what may have run already.
    SendAgainDialog {
        id: repeatDialog
        objectName: "batchRepeatDialog"
        wordsName: "batchRepeatWords"
        // The item that it begins with, and where that stands by now: -1 for all of the Batch, -2 when it has gone.
        property bool whole: true
        readonly property ItemSelectionModel first: ItemSelectionModel { model: panel.batch ? panel.batch.items : null }
        function row() { return whole ? -1 : first.selectedIndexes.length > 0 ? first.selectedIndexes[0].row : -2 }
        function askFrom(at, asked) {
            whole = at < 0
            if (!whole)
                first.select(panel.batch.items.index(at, 0), ItemSelectionModel.ClearAndSelect)
            ask(asked, qsTr("Send items again?"))
        }
        of: panel.batch
        now: () => row() === -2 ? null : wayOn.question(row())
        able: () => row() === -1 ? panel.batch.canExecute && !panel.pending : panel.canExecuteFrom(row(), panel.providerRevision)
        changed: qsTr("Not run: the Batch changed while it was asked about.")
        onRun: if (whole) wayOn.send(-1); else panel.executeFrom(row())
    }
}
