// The transfers of a device's files: each download, open and write with its
// progress, how it ended and what can be done next - Cancel, Try again, Write
// anyway, Show in folder. Device files shows it under its list; a host may
// give it a dock of its own instead (fill: true). Why one failed is never cut:
// it has a line of its own where there is no room beside the name. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ThemedPane {
    id: transfersPane
    objectName: "deviceTransfersPane"
    padding: 0

    required property var transfers
    property bool reducedMotion: Motion.reduced
    // In a dock of its own: the whole height, and a line when there is nothing.
    property bool fill: false
    // A file that is read to be shown is a row here too. False where its own tab says how far it is: it
    // is left out then, and Cancel all leaves it alone. May still change.
    property bool openingsShown: true
    readonly property int count: transferList.count
    // The rows to be seen: all of them, or those that are not read to be shown. May still change.
    readonly property int shown: openingsShown ? count : own.shown

    signal showInFolderRequested(string localPath)
    // Write anyway, Write again and Try again of a write that did not end well: the host asks, and writes
    // by retry(rowOfId(id), overwrite). Where nobody listens a press writes at once. May still change.
    signal writeAgainRequested(string id, bool overwrite)

    // DeviceFileTransfers.State, in its order.
    readonly property int stateWaiting: 0
    readonly property int stateReading: 1
    readonly property int stateSaved: 2
    readonly property int stateCancelled: 3
    readonly property int stateFailed: 4
    readonly property int stateWriting: 5
    readonly property int stateWritten: 6
    // DeviceFileTransfers.Outcome, as numbers.
    readonly property int outcomeNotChecked: 3
    readonly property int outcomeChanged: 4
    readonly property int outcomeNotKnown: 5
    readonly property int outcomePartial: 8
    readonly property int outcomeFailed: 9
    readonly property int finishedTransfers: transfers.rowCount() - transfers.activeCount
    // In a dock the dock's title names it: the bar holds only the actions,
    // shown while one applies; under the file list it carries its own title.
    readonly property bool actionsShown: !fill || own.running >= 2 || own.ended > 0

    QtObject {
        id: own
        property int shown: 0
        property int shownRunning: 0
        // Of the rows to be seen.
        readonly property int running: transfersPane.openingsShown ? transfersPane.transfers.activeCount : shownRunning
        readonly property int ended: transfersPane.openingsShown ? transfersPane.finishedTransfers : shown - shownRunning
        // DeviceFileTransfers' ActiveRole and OpeningRole, as numbers.
        function active(row) { return transfersPane.transfers.data(transfersPane.transfers.index(row, 0), Qt.UserRole + 10) === true }
        function opening(row) { return transfersPane.transfers.data(transfersPane.transfers.index(row, 0), Qt.UserRole + 11) === true }
        function count() {
            let all = 0, active = 0
            for (let row = 0; row < transfersPane.transfers.rowCount(); ++row) {
                if (own.opening(row))
                    continue
                ++all
                active += own.active(row) ? 1 : 0
            }
            shown = all
            shownRunning = active
        }
        // The row that runs, brought into sight when it begins: it is not to be under those that have ended.
        property string seen: ""
        function follow() {
            // Not laid out yet: once it is.
            if (transferList.height < Type.rowHeight)
                return
            for (let row = 0; row < transferList.count; ++row) {
                const state = transfersPane.transfers.stateAt(row)
                if (state !== transfersPane.stateReading && state !== transfersPane.stateWriting)
                    continue
                const id = transfersPane.transfers.idAt(row)
                if (seen !== id && (transfersPane.openingsShown || !own.opening(row)))
                    transferList.positionViewAtIndex(row, ListView.Contain)
                seen = id
                return
            }
        }
        // "The device could not read it, tried 2 times."
        function sentence(words, tries) {
            const said = words.charAt(0).toUpperCase() + words.substring(1), whole = said.endsWith(".")
            return tries < 2 ? (whole ? said : said + ".")
                 : whole ? qsTr("%1 Tried %L2 times.").arg(said).arg(tries) : qsTr("%1, tried %L2 times.").arg(said).arg(tries)
        }
        property bool asks: false
        // A press asks, here or by the host's own hand: then its words say so.
        readonly property bool dots: asks || !!transfersPane.transfers && transfersPane.transfers.asksFirst === true
        function writeAgain(row, overwrite) {
            if (asks)
                transfersPane.writeAgainRequested(transfersPane.transfers.idAt(row), overwrite)
            else
                transfersPane.transfers.retry(row, overwrite)
        }
    }
    Component.onCompleted: {
        own.asks = Listeners.any(transfersPane, "writeAgainRequested")
        own.count()
    }
    onTransfersChanged: own.count()
    Connections {
        target: transfersPane.transfers
        function onRowsInserted() { own.count() }
        function onRowsRemoved() { own.count() }
        function onModelReset() { own.count() }
        function onDataChanged() { own.count() }
        function onSummaryChanged() {
            own.count()
            Qt.callLater(own.follow)
        }
    }
    FontMetrics { id: small; font.pointSize: Type.caption }

    // Under the file list, at most four rows; in a dock, whatever it is given.
    // The bar is a row high in the layout whatever it holds: counting its
    // content's height (a caption, with nothing but the title) cut the row
    // under it at the foot, where its progress runs.
    implicitHeight: fill ? 120 : (actionsShown ? Type.rowHeight : 0)
                                 + Math.min(transferList.contentHeight, 4 * Type.rowHeight)
    background: Item {}

    Label {
        objectName: "deviceTransfersEmpty"
        anchors.centerIn: parent
        visible: transfersPane.fill && transferList.count === 0
        font.pointSize: Type.caption
        color: Theme.textSecondary
        text: qsTr("No transfers yet. Downloads and writes show here.")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // The actions stay put above the rows, however far they scroll.
        RowLayout {
            id: actionRow
            objectName: "deviceFilesTransfersBar"
            visible: transfersPane.actionsShown
            Layout.fillWidth: true
            Layout.preferredHeight: Type.rowHeight
            spacing: Type.padding

            Item { Layout.fillWidth: true; visible: transfersPane.fill }
            Label {
                objectName: "deviceFilesTransfersHeading"
                visible: !transfersPane.fill
                // The links beside it keep their words.
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                Layout.leftMargin: Type.padding
                font.pointSize: Type.caption
                font.weight: Type.headingWeight
                color: Theme.textSecondary
                text: qsTr("Transfers")
            }
            LinkButton {
                objectName: "deviceFilesCancelAll"
                Layout.rightMargin: own.ended > 0 ? 0 : Type.padding
                visible: own.running >= 2
                text: qsTr("Cancel all")
                onClicked: {
                    if (transfersPane.openingsShown) {
                        transfersPane.transfers.cancelAll()
                        return
                    }
                    for (let row = transferList.count - 1; row >= 0; --row)
                        if (own.active(row) && !own.opening(row))
                            transfersPane.transfers.cancel(row)
                }
            }
            LinkButton {
                objectName: "deviceFilesClearFinished"
                Layout.rightMargin: Type.padding
                visible: own.ended > 0
                text: qsTr("Clear finished")
                onClicked: transfersPane.transfers.clearFinished()
            }
        }

        ListView {
            id: transferList
            objectName: "deviceFilesTransfers"
            Layout.fillWidth: true
            Layout.fillHeight: true
            // Always shown: hidden while empty, this list stayed hidden when rows
            // came (the client's Transfers dock on Qt 6.12; not reproduced in a
            // smaller case). The empty line above says when there is nothing.
            clip: true
            model: transfersPane.transfers
            onHeightChanged: Qt.callLater(own.follow)

            delegate: Item {
                id: transferRow
                objectName: "deviceFileTransfer"
                required property int index
                required property string name
                required property string localPath
                required property int state
                required property string figures
                required property string result
                required property real progress
                required property bool active
                // Read to be shown in the Viewer, not saved for the user.
                required property bool opening
                // A copy written to the device, and how it ended.
                required property bool upload
                required property int outcome
                required property int tries
                required property string amount
                required property string timeLeft

                readonly property bool failed: state === transfersPane.stateFailed
                readonly property bool saved: state === transfersPane.stateSaved
                // Written, but not as it was meant: read back different, or not checked.
                readonly property bool warned: state === transfersPane.stateWritten
                                               && outcome !== 1 && outcome !== 0
                // After a conflict or a part write the copy can be written anyway;
                // after a plain failure it can be tried again, and a download that was cancelled.
                readonly property bool writeAnyway: upload && !active
                    && (outcome === transfersPane.outcomeChanged || outcome === transfersPane.outcomeNotKnown
                        || outcome === transfersPane.outcomePartial)
                // A write from here goes to the device at one press, unless the program is locked.
                readonly property bool permitted: !upload || transfersPane.transfers.allowChanges
                readonly property bool tryAgain: upload ? !active && (outcome === transfersPane.outcomeFailed
                                                                      || outcome === transfersPane.outcomeNotChecked)
                                                        : failed || state === transfersPane.stateCancelled

                // How it ended, and why, whole: beside the name where it has room, else on a line of its own.
                readonly property string reason: active ? "" : alarming ? own.sentence(result, tries) : result
                readonly property color reasonColor: alarming ? Theme.textPrimary : warned ? Theme.warning
                    : saved || state === transfersPane.stateWritten ? Theme.textSecondary : Theme.textMuted
                readonly property real around: 5 * Type.padding + Type.iconSize
                    + (alarming ? Type.iconSize + Type.padding : 0)
                    + (cancelLink.visible ? cancelLink.implicitWidth : 0) + (retryLink.visible ? retryLink.implicitWidth : 0)
                    + (writeLink.visible ? writeLink.implicitWidth : 0) + (showButton.visible ? showButton.implicitWidth : 0)
                readonly property real nameMost: Math.min(Math.ceil(nameLabel.implicitWidth), transferList.width / 3)
                readonly property bool below: !active && around + nameMost + Math.ceil(small.advanceWidth(reason)) > width
                // While it runs: the rate gives way first, then the amount; the time left stays.
                readonly property string fitting: {
                    if (timeLeft.length === 0 && amount.length === 0)
                        return figures
                    const ways = timeLeft.length > 0 ? [figures, qsTr("%1 · %2").arg(amount).arg(timeLeft), timeLeft] : [figures, amount]
                    const said = ways.map(way => opening ? qsTr("Opening · %1").arg(way) : way)
                    return said.find(way => small.advanceWidth(way) <= width - around - nameMost) || said[said.length - 1]
                }

                width: transferList.width
                readonly property bool listed: transfersPane.openingsShown || !opening
                visible: listed
                // A row high, as every list's: the progress runs along its foot.
                height: !listed ? 0 : below ? Type.rowHeight + reasonBelow.implicitHeight + Type.tight : Type.rowHeight
                HoverHandler { id: rowHover }
                ToolTip.visible: rowHover.hovered && !permitted && (tryAgain || writeAnyway)
                ToolTip.delay: 700
                ToolTip.text: qsTr("Changes to the device are locked.")
                Rectangle {
                    anchors.fill: parent
                    color: rowHover.hovered ? Theme.stateHover : "transparent"
                }
                // A failure, or a write stopped part way.
                readonly property bool alarming: !active && (failed || (upload && outcome === transfersPane.outcomePartial))

                Label {
                    id: reasonBelow
                    objectName: "deviceFileTransferReason"
                    visible: transferRow.below
                    anchors {
                        left: parent.left; right: parent.right; bottom: parent.bottom
                        leftMargin: 2 * Type.padding + Type.iconSize; rightMargin: Type.padding; bottomMargin: Type.tight
                    }
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pointSize: Type.caption
                    color: transferRow.reasonColor
                    text: transferRow.reason
                    ToolIcon {
                        visible: transferRow.alarming
                        x: -Type.iconSize - Type.padding
                        width: Type.iconSize
                        height: Type.iconSize
                        name: "error"
                        color: Theme.error
                        Accessible.ignored: true
                    }
                }
                RowLayout {
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                    height: Type.rowHeight
                    anchors.leftMargin: Type.padding
                    anchors.rightMargin: Type.padding
                    spacing: Type.padding

                    // Which way it goes: up to the device, or down from it.
                    ToolIcon {
                        objectName: "deviceFileTransferDirection"
                        Layout.preferredWidth: Type.iconSize
                        Layout.preferredHeight: Type.iconSize
                        name: transferRow.upload ? "upload" : "download"
                        color: Theme.textSecondary
                        Accessible.ignored: true
                    }
                    Label {
                        id: nameLabel
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: transferRow.below ? transferRow.width - transferRow.around : transferList.width / 3
                        color: Theme.textPrimary
                        text: transferRow.name
                        Accessible.name: transferRow.upload ? qsTr("%1, written to the device").arg(transferRow.name)
                                                            : transferRow.name
                        // A long path, where the device has two of the name: the whole of it on hover.
                        HoverHandler { id: nameHover }
                        ToolTip.visible: nameHover.hovered && truncated
                        ToolTip.text: text
                    }
                    Item { Layout.fillWidth: true }
                    // A failure's glyph in the error colour; its words stay readable.
                    ToolIcon {
                        objectName: "deviceFileTransferAlarm"
                        visible: transferRow.alarming && !transferRow.below
                        Layout.preferredWidth: Type.iconSize
                        Layout.preferredHeight: Type.iconSize
                        name: "error"
                        color: Theme.error
                        Accessible.ignored: true
                    }
                    Label {
                        objectName: "deviceFileTransferFigures"
                        visible: !transferRow.below
                        Layout.maximumWidth: Math.max(0, transferRow.width - transferRow.around - transferRow.nameMost)
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        font.pointSize: Type.caption
                        color: transferRow.active ? Theme.textSecondary : transferRow.reasonColor
                        textFormat: Text.PlainText
                        text: transferRow.active && transferRow.amount.length === 0 && transferRow.opening
                                  ? qsTr("Opening · %1").arg(transferRow.figures)
                            : transferRow.active ? transferRow.fitting
                            : transferRow.reason
                        // Cut by a narrow panel: the whole of it on hover.
                        HoverHandler { id: figuresHover }
                        ToolTip.visible: figuresHover.hovered && truncated
                        ToolTip.text: text
                    }
                    LinkButton {
                        id: cancelLink
                        objectName: "deviceFileTransferCancel"
                        visible: transferRow.active
                        text: qsTr("Cancel")
                        Accessible.name: qsTr("Cancel %1").arg(transferRow.name)
                        onClicked: transfersPane.transfers.cancel(transferRow.index)
                    }
                    LinkButton {
                        id: retryLink
                        objectName: "deviceFileTransferRetry"
                        visible: transferRow.tryAgain
                        text: transferRow.upload && own.dots ? qsTr("Try again…") : qsTr("Try again")
                        Accessible.name: qsTr("Try %1 again").arg(transferRow.name)
                        enabled: transferRow.permitted
                        Accessible.description: enabled ? "" : qsTr("Changes to the device are locked.")
                        // Written but not read back: its record is gone, so again anyway.
                        onClicked: transferRow.upload ? own.writeAgain(transferRow.index, transferRow.outcome === transfersPane.outcomeNotChecked)
                                                      : transfersPane.transfers.retry(transferRow.index)
                    }
                    LinkButton {
                        id: writeLink
                        objectName: "deviceFileTransferWriteAnyway"
                        visible: transferRow.writeAnyway
                        text: transferRow.outcome === transfersPane.outcomePartial ? (own.dots ? qsTr("Write again…") : qsTr("Write again"))
                                                                                   : own.dots ? qsTr("Write anyway…") : qsTr("Write anyway")
                        Accessible.name: transferRow.outcome === transfersPane.outcomePartial
                                         ? qsTr("Write %1 to the device again").arg(transferRow.name)
                                         : qsTr("Write %1 to the device anyway").arg(transferRow.name)
                        enabled: transferRow.permitted
                        Accessible.description: enabled ? "" : qsTr("Changes to the device are locked.")
                        onClicked: own.writeAgain(transferRow.index, true)
                    }
                    IconToolButton {
                        id: showButton
                        objectName: "deviceFileTransferShow"
                        // A copy read for the Viewer lives in the temporary folder.
                        visible: transferRow.saved && !transferRow.opening && !transferRow.upload
                        implicitHeight: Type.rowHeight
                        implicitWidth: Type.rowHeight
                        iconName: "folder"
                        text: qsTr("Show %1 in its folder").arg(transferRow.name)
                        onClicked: transfersPane.showInFolderRequested(transferRow.localPath)
                    }
                }
                // A waiting row has no bar: only the file being read has one.
                ProgressLine {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: Type.padding
                    anchors.rightMargin: Type.padding
                    thickness: 2
                    progress: transferRow.progress
                    running: transferRow.state === transfersPane.stateReading || transferRow.state === transfersPane.stateWriting
                    reducedMotion: transfersPane.reducedMotion
                    description: transferRow.upload ? qsTr("Writing %1").arg(transferRow.name)
                                                    : qsTr("Downloading %1").arg(transferRow.name)
                    valueText: transferRow.figures
                }
            }
        }
    }
}
