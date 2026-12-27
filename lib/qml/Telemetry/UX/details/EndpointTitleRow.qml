// Details' title row (DE-3): the path on the left; from the right edge the
// panel's own action - Read, Execute or Call, always there, or the host's -
// and left of it one place for either the notice that changes are off, or
// Cancel and Apply. While a Field is edited Read stays where it was, grey: a
// hand used to Read must not write. Only where the three leave the title less
// than six characters does Read go, and then the actions take a row of their
// own. In the order of Tab: path, notice, Cancel, Apply, Read. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: row
    objectName: "endpointTitleRow"
    // The EndpointPanel this is the title of.
    required property var panel
    // The width its owner lays it out at, known before the layout sets it: the
    // height follows from it.
    property real available: width
    // Where the notice goes when it is not in this row.
    property Item strip: null
    readonly property bool noticeInRow: notice.reason.length > 0 && noticeFits
    // Where the notice stands. It goes from where it stood: an item given
    // another parent loses the focus without a word.
    readonly property Item noticePlace: noticeInRow || strip === null ? noticeSlot : strip
    function placeNotice() {
        if (notice.reason.length > 0)
            notice.parent = noticePlace
    }
    onNoticePlaceChanged: placeNotice()
    readonly property real noticeHeight: notice.stripHeight

    // The pane has the width of a table with its facts beside it, and has them.
    property bool wide: false
    property bool factsBeside: false
    // A draft over values the device gave.
    property bool draftOpen: false
    // An open editor holds what is no value: no draft has it, and Cancel, Apply
    // and Read stand as over one until it is put right or left.
    property bool inputRefused: false
    signal allowed()
    // A button went, or turned grey, with the focus on it.
    signal focusFreed(bool shown)

    readonly property int columns: wraps ? 1 : 2
    implicitHeight: wraps ? 2 * Type.controlHeight + Type.tight : Type.controlHeight

    readonly property bool ownActions: panel.actionsComponent === null
    // Its own action runs. A Batch keeps the provider busy too: that greys the
    // buttons and is not theirs to say.
    readonly property bool working: panel.providerBusy && panel.statusInfo.working !== false
    readonly property bool fieldShown: !!panel.fieldActions && !panel.commandSelected && !panel.serviceSelected
    // The draft goes with its write, and comes back when that is refused: its
    // buttons stay meanwhile, and it is Apply that says what is going on.
    readonly property bool applying: panel.providerBusy && panel.selectedCategory === 1
        && draftOf.length > 0 && draftOf === panel.selection
    // A Command or a Service with its start values is not sent beside what was typed before
    // a break: that is put in first, or a value typed.
    readonly property bool typedWaits: panel.statusInfo.typedBefore === true
    readonly property string typedFirst: qsTr("Put in what was typed before the break, or type a value. As it stands it has its start values.")
    readonly property bool drafting: ownActions && fieldShown && (panel.editing || applying || inputRefused)
    // The endpoint edited when the provider was last free.
    property string draftOf: ""
    function noteRest() {
        if (!panel.providerBusy)
            draftOf = panel.editing ? panel.selection : ""
    }
    // Later: both have changed by then, in whichever order.
    Connections {
        target: row.panel
        function onEditingChanged() { Qt.callLater(row.noteRest) }
        function onProviderBusyChanged() { Qt.callLater(row.noteRest) }
    }
    Component.onCompleted: noteRest()
    readonly property real gap: Type.groupSpacing
    // The least a title is cut to beside its actions.
    readonly property real titleLeast: Type.bodyPixels * 6
    // Read gives way to Cancel and Apply only where the three do not fit.
    readonly property bool readFits: {
        const three = widthOf(cancelButton) + widthOf(applyButton) + widthOf(refreshButton) + 2 * gap
        return !drafting || !draftOpen && !applying || available - three - gap >= titleLeast
    }
    readonly property real actionsWidth: ownActions ? selectionActions.implicitWidth : hostActions.implicitWidth
    readonly property bool wraps: actionsWidth > 0 && available - actionsWidth - gap < titleLeast
    // What the title and the notice share.
    readonly property real room: wraps ? available : available - (actionsWidth > 0 ? actionsWidth + gap : 0)
    // The notice: beside the whole path; where a table stands beside its facts,
    // or the panel is that wide, beside a path that gives way, so that turning
    // changes on moves no row.
    readonly property bool noticeFits: {
        const left = room - notice.naturalWidth - gap
        if (wraps || left < titleLeast)
            return false
        return notice.buttonOnly || factsBeside || left >= titleLabel.implicitWidth
            || (wide && left >= titleLabel.shortestWidth)
    }
    function widthOf(button) { return Math.max(button.implicitWidth, button.Layout.minimumWidth) }

    // The panel's one primary action: Apply, Execute or Call.
    component AccentAction: ActionButton {
        font.weight: Type.headingWeight
        palette.button: Theme.accent
        palette.buttonText: Theme.accentForeground
        palette.brightText: Theme.accentForeground
        palette.disabled.button: Theme.surfaceDisabled
        palette.disabled.buttonText: Theme.textDisabled
        onFocusFreed: shown => row.focusFreed(shown)
    }

    // The title is a breadcrumb (the review's 14.3): the path label with its
    // leaf DemiBold; each group before it a link that shows the group in the
    // Device tree. One Tab stop: Left and Right move between the groups, Enter
    // shows one.
    PathLabel {
        id: titleLabel
        objectName: "endpointSelectionTitle"
        path: row.panel.title
        font: row.panel.font
        leafWeight: Type.headingWeight
        interactive: true
        width: Math.max(0, row.room - (row.noticeInRow ? notice.naturalWidth + row.gap : 0))
        height: Type.controlHeight
        Accessible.role: Accessible.Heading
        onSegmentActivated: function(groupPath) { row.panel.revealGroup(groupPath) }
    }
    Item {
        id: noticeSlot
        x: row.room - width
        width: row.noticeInRow ? notice.naturalWidth : 0
        height: Type.controlHeight
        EndpointNotice {
            id: notice
            onReasonChanged: row.placeNotice()
            width: parent ? parent.width : 0
            height: inRow ? Type.controlHeight : stripHeight
            reason: row.panel.refusalText
            busy: row.panel.providerBusy
            inRow: row.noticeInRow
            buttonOnly: row.drafting
            onAllowed: row.allowed()
            onFocusFreed: shown => row.focusFreed(shown)
        }
    }
    Loader {
        id: hostActions
        objectName: "endpointHostActions"
        active: !row.ownActions
        visible: active
        sourceComponent: row.panel.actionsComponent
        x: row.width - width
        y: row.wraps ? Type.controlHeight + Type.tight : 0
        height: Type.controlHeight
    }
    RowLayout {
        id: selectionActions
        objectName: "endpointSelectionActions"
        visible: row.ownActions
        x: row.width - width
        y: row.wraps ? Type.controlHeight + Type.tight : 0
        width: implicitWidth
        height: Type.controlHeight
        spacing: row.gap
        // The cells are the editor: a draft exists from the first change, and
        // only then are there Cancel and Apply.
        ActionButton {
            id: cancelButton
            objectName: "cancelEditButton"
            words: qsTr("Cancel")
            visible: row.drafting
            enabled: !row.panel.providerBusy
            tip: row.panel.statusInfo.unanswered === true
                 ? qsTr("Clears the typed value. The write was already sent and cannot be undone")
                 : qsTr("Put back the values read; nothing is written")
            onClicked: row.panel.fieldActions.cancelEdit()
            onFocusFreed: shown => row.focusFreed(shown)
        }
        AccentAction {
            id: applyButton
            objectName: "applyButton"
            words: qsTr("Apply"); busyWords: qsTr("Applying…")
            working: row.working && (row.applying || row.panel.editing && row.panel.selectedCategory === 1)
            visible: row.drafting
            enabled: !row.panel.providerBusy && !!row.panel.fieldActions && row.panel.fieldActions.canApply && !row.inputRefused
            tip: qsTr("Write once, then read the device again (Ctrl+Enter). Undo does not take a write back.")
            onClicked: row.panel.fieldActions.apply()
        }
        ActionButton {
            id: refreshButton
            objectName: "refreshButton"
            words: qsTr("Read"); busyWords: qsTr("Reading…")
            // An Apply under way is Apply's to say.
            working: row.working && row.panel.selectedCategory === 1 && !row.draftOpen && !row.applying
            visible: row.ownActions && row.fieldShown && row.readFits
            enabled: !row.panel.providerBusy && !!row.panel.fieldActions && row.panel.fieldActions.canRefresh && !row.draftOpen
            tip: qsTr("Read this Field from the device")
            onClicked: row.panel.fieldActions.refresh()
            onFocusFreed: shown => row.focusFreed(shown)
        }
        AccentAction {
            id: executeButton
            objectName: "executeButton"
            words: qsTr("Execute"); busyWords: qsTr("Executing…")
            working: row.working && row.panel.selectedCategory === 2
            visible: row.ownActions && !!row.panel.calls && row.panel.commandSelected
            enabled: !row.panel.providerBusy && !!row.panel.calls && row.panel.calls.canExecute && !row.inputRefused
            tip: row.typedWaits && !enabled ? row.typedFirst : qsTr("Send the Command once (Ctrl+Enter). Undo does not take it back.")
            onClicked: row.panel.calls.executeCommand()
        }
        AccentAction {
            id: callButton
            objectName: "callServiceButton"
            words: qsTr("Call"); busyWords: qsTr("Calling…")
            working: row.working && row.panel.selectedCategory === 3
            visible: row.ownActions && !!row.panel.calls && row.panel.serviceSelected
            enabled: !row.panel.providerBusy && !!row.panel.calls && row.panel.calls.canCallService && !row.inputRefused
            tip: row.typedWaits && !enabled ? row.typedFirst : qsTr("Send one request (Ctrl+Enter). Undo does not take it back.")
            onClicked: row.panel.calls.callService()
        }
    }
}
