// Which run of a recording is shown, "Today 22:26", and in its popup every run of it,
// newest first - its span, or "now · Recording" while it is written - with the file's
// path, Copy path and Show in folder at its foot. Above the runs, once there are two,
// All runs shows every run one after another on the time of day (TR-4). Where they are of
// more than one device, each device has its name over its runs, the one recorded last first,
// and beside them stands the newest run of each recording that lies beside this file. The Telemetry
// Client's Trend has had it since TR-2; the names of its objects are from there. MIT.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
import "HistoryWords.js" as Words

Button {
    id: picker
    objectName: "trendRunPicker"
    required property var history
    // The recording's counts while it is written, from the host.
    property string recordingDetail: ""
    // The rows are the sessions of the runs: the title says how one ended.
    readonly property bool sessions: history.wholeRuns !== true
    // "at 19 Dec": the day in view, where it is another than the run began; and in a narrow place
    // the run by its day alone beside it.
    property string dayInView: ""
    property bool brief: false
    // How large the file is and what a day adds, asked when the list opens.
    property string sizeWords: ""
    signal showInFolderRequested(string localPath)
    readonly property var current: history.run
    readonly property bool ofSeveral: history.ofSeveral === true
    // Whose the shown run is, where that is a question.
    readonly property string whose: ofSeveral && !history.allRuns && current && current.whose ? current.whose : ""
    readonly property string tooltip: current && current.tooltip
                                      ? [whose, current.tooltip, history.writing ? recordingDetail : ""].filter(each => each.length > 0).join("\n")
                                      : ""
    Layout.fillWidth: true
    Layout.minimumWidth: Math.min(6 * Type.bodyPixels, implicitWidth)
    Layout.maximumWidth: Math.min(implicitWidth, (whose.length > 0 ? 28 : 20) * Type.bodyPixels)
    flat: true
    focusPolicy: Qt.TabFocus
    readonly property string when: !current || !current.label ? qsTr("No run") : dayInView.length === 0 ? current.label
          : qsTr("%1, %2").arg(brief && current.startUtcMs ? Words.dayName(current.startUtcMs) : current.label).arg(dayInView)
    text: whose.length > 0 && !brief ? qsTr("%1 · %2", "Today 14:20 · Pump 3").arg(when).arg(whose) : when
    contentItem: RowLayout {
        spacing: Type.tight
        Text {
            Layout.fillWidth: true
            text: picker.text
            font: picker.font
            color: Theme.textPrimary
            // The end of whose it is stays: of two boards of one kind it is what tells.
            elide: picker.whose.length > 0 ? Text.ElideMiddle : Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            Accessible.ignored: true
        }
        Text {
            text: "▾" // untranslated: a pictogram
            font: picker.font
            color: Theme.textSecondary
            Accessible.ignored: true
        }
    }
    Accessible.name: sessions ? qsTr("Run") : qsTr("Run, %1").arg(text)
    Accessible.description: tooltip
    ToolTip.visible: hovered && !runs.visible && tooltip.length > 0
    ToolTip.delay: 700
    ToolTip.text: tooltip
    onClicked: {
        if (runs.opened) {
            runs.close()
            return
        }
        picker.history.refresh()
        sizeWords = Words.pace(picker.history.fileBytes(), picker.history.runs)
        runs.open()
    }
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    HistoryRows {
        id: runRows
        entries: picker.rowsOf(picker.history.runs, picker.history.beside ?? [])
        words: ["title", "detail", "tooltip", "amber", "whose", "group"]
        view: list
        active: runs.visible
    }
    // By device and not by what it is called: two may be called the same, and one otherwise in a moment.
    readonly property var calls: (runRows.entries ?? []).reduce((all, row) => {
        all[row.group] = row.whose
        return all
    }, ({}))
    // A heading is made once, with its first row: other devices, or in another order, begin the list anew. One more run of the
    // same ones does not.
    readonly property string headings: Object.keys(calls).join("\n")
    // The run that is marked in the list: the view moves its index a moment after its rows have moved.
    property string marked: ""
    onHeadingsChanged: {
        const key = marked
        runRows.begin()
        list.currentIndex = key.length > 0 ? runRows.rowOf(key) : -1
        runRows.show()
    }
    // amber: it was cut short, or something went wrong within it. By device where they are of several.
    function rowsOf(runs, beside) {
        const row = (run, key) => ({ key: key, title: run.title, detail: run.detail, tooltip: run.tooltip ?? "", at: run.startUtcMs ?? 0,
                                     amber: run.unclean === true || run.wrongs > 0, whose: picker.ofSeveral ? run.whose ?? "" : "",
                                     group: picker.ofSeveral ? "of:" + (run.device ?? "") : "" }) // untranslated: a key
        const all = runs.map(run => row(run, run.key)).concat(beside.map(run => row(run, besides + run.key)))
        if (beside.length === 0 && !picker.ofSeveral)
            return all
        all.sort((one, other) => other.at - one.at)
        const devices = [...new Set(all.map(each => each.group))]
        return devices.reduce((rows, group) => rows.concat(all.filter(each => each.group === group)), [])
    }
    readonly property string besides: "beside:" // untranslated: a key
    function closeList() { runs.close() }
    // The run's index in history.runs now; -1 when it is there no more.
    function indexOf(key) { return history.runs.findIndex(function(run) { return run.key === key }) }

    HistoryPopup {
        id: runs
        objectName: "trendRunPopup"
        y: picker.height
        width: Math.max(picker.width, Math.min(29 * Type.bodyPixels, (Overlay.overlay ? Overlay.overlay.width : 380) - 2 * Type.padding))
        onOpened: {
            if (picker.history.allRuns && allRuns.visible) {
                list.currentIndex = -1
                allRuns.forceActiveFocus(Qt.PopupFocusReason)
            } else {
                list.currentIndex = runRows.rowOf(picker.current.key)
                runRows.show()
                list.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
        contentItem: ColumnLayout {
            spacing: Type.tight
            Label {
                objectName: "historyRunsTitle"
                visible: !picker.sessions
                Layout.fillWidth: true
                leftPadding: Type.padding
                topPadding: Type.tight
                text: qsTr("Runs, each from a start of recording to its end")
                wrapMode: Text.Wrap
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
            // Every run on one axis: offered once the recording has two.
            ItemDelegate {
                id: allRuns
                objectName: "trendAllRuns"
                readonly property var entry: picker.history.allRunsEntry
                visible: entry.runs !== undefined && entry.runs > 1
                Layout.fillWidth: true
                highlighted: activeFocus
                // The Theme's own look: a popup takes the window's palette, whatever style that is of.
                background: Rectangle {
                    implicitHeight: 40
                    radius: Type.radius
                    color: allRuns.down ? Theme.statePressed : allRuns.highlighted ? Theme.stateSelected : allRuns.hovered ? Theme.stateHover : "transparent"
                }
                padding: Type.tight
                leftPadding: Type.padding
                contentItem: ColumnLayout {
                    spacing: 0
                    Text {
                        Layout.fillWidth: true
                        text: allRuns.entry.title !== undefined ? allRuns.entry.title : ""
                        elide: Text.ElideRight
                        font.bold: picker.history.allRuns
                        color: Theme.textPrimary
                        Accessible.ignored: true
                    }
                    Text {
                        Layout.fillWidth: true
                        text: allRuns.entry.detail !== undefined ? allRuns.entry.detail : ""
                        elide: Text.ElideRight
                        font.pointSize: Type.caption
                        color: allRuns.highlighted ? Theme.textPrimary : Theme.textMuted
                        Accessible.ignored: true
                    }
                }
                Accessible.name: (entry.title !== undefined ? entry.title : "") + ", " + (entry.detail !== undefined ? entry.detail : "")
                Accessible.description: entry.tooltip !== undefined ? entry.tooltip : ""
                ToolTip.visible: hovered
                ToolTip.delay: 700
                ToolTip.text: entry.tooltip !== undefined ? entry.tooltip : ""
                KeyNavigation.down: list
                Keys.onReturnPressed: choose()
                Keys.onEnterPressed: choose()
                onClicked: choose()
                function choose() {
                    picker.history.selectAllRuns()
                    runs.close()
                }
            }
            Rectangle { visible: allRuns.visible; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outlineVariant }
            ListView {
                id: list
                objectName: "trendRuns"
                Layout.fillWidth: true
                readonly property real most: Type.rowHeight * 2 * 8
                Layout.preferredHeight: Math.ceil(Math.min(contentHeight, most))
                clip: true
                model: runRows.model
                keyNavigationEnabled: true
                onCurrentIndexChanged: picker.marked = currentIndex >= 0 ? runRows.keyAt(currentIndex) : ""
                // Every row is there, or their height would be a guess and the bar one too.
                cacheBuffer: 4000
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.most ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Runs of this recording")
                Keys.onReturnPressed: list.choose(list.currentIndex)
                Keys.onEnterPressed: list.choose(list.currentIndex)
                // Up from the newest run: All runs above it.
                Keys.onUpPressed: event => {
                    if (list.currentIndex <= 0 && allRuns.visible) {
                        list.currentIndex = -1
                        allRuns.forceActiveFocus(Qt.TabFocusReason)
                    } else {
                        list.decrementCurrentIndex()
                    }
                }
                function choose(index) {
                    const key = index >= 0 ? runRows.keyAt(index) : ""
                    if (key.startsWith(picker.besides))
                        picker.history.openBeside(key.slice(picker.besides.length))
                    else if (key.length > 0)
                        picker.history.selectRun(picker.indexOf(key))
                    runs.close()
                }
                section.property: picker.ofSeveral ? "group" : "" // untranslated: a role
                section.delegate: Label {
                    required property string section
                    objectName: "trendRunsOf"
                    width: list.width
                    leftPadding: Type.padding
                    rightPadding: Type.groupSpacing + Type.tight
                    topPadding: Type.spacing
                    text: picker.calls[section] ?? ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.pointSize: Type.caption
                    font.weight: Type.headingWeight
                    color: Theme.textSecondary
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                // What the host says of the others beside this file: that there are more of them than stand here.
                footer: Item {
                    width: list.width
                    height: note.visible ? note.implicitHeight : 0
                    Label {
                        id: note
                        objectName: "trendRunsNote"
                        width: parent.width
                        visible: text.length > 0
                        padding: Type.padding
                        text: picker.history.besideNote ?? ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pointSize: Type.caption
                        color: Theme.textMuted
                    }
                }
                delegate: ItemDelegate {
                    id: row
                    required property string key
                    required property string title
                    required property string detail
                    required property string tooltip
                    required property bool amber
                    required property int index
                    objectName: "trendRun_" + index
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    background: Rectangle {
                        implicitHeight: 40
                        radius: Type.radius
                        color: row.down ? Theme.statePressed : row.highlighted ? Theme.stateSelected : row.hovered ? Theme.stateHover : "transparent"
                    }
                    padding: Type.tight
                    leftPadding: Type.padding
                    rightPadding: Type.groupSpacing + Type.tight // the bar's
                    contentItem: ColumnLayout {
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: row.title
                            elide: Text.ElideRight
                            font.bold: row.key === picker.current.key && !picker.history.allRuns
                            color: row.amber && picker.sessions ? Theme.warning : Theme.textPrimary
                            Accessible.ignored: true
                        }
                        Text {
                            Layout.fillWidth: true
                            text: row.detail
                            visible: text.length > 0
                            wrapMode: Text.Wrap
                            maximumLineCount: picker.sessions ? 1 : 4
                            elide: Text.ElideRight
                            font.pointSize: Type.caption
                            color: row.highlighted ? Theme.textPrimary : row.amber && !picker.sessions ? Theme.warning : Theme.textMuted
                            Accessible.ignored: true
                        }
                    }
                    required property string whose
                    Accessible.name: [row.whose, row.title, row.detail].filter(each => each.length > 0).join(", ")
                    Accessible.description: row.tooltip
                    ToolTip.visible: hovered
                    ToolTip.delay: 700
                    ToolTip.text: row.tooltip
                    onClicked: list.choose(row.index)
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outlineVariant }
            Label {
                objectName: "trendRunPath"
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: picker.sessions ? picker.history.databasePath : Words.desktopPath(picker.history.databasePath)
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.pointSize: Type.caption
                color: Theme.textSecondary
                Accessible.name: qsTr("Recording file %1").arg(picker.history.databasePath)
                HoverHandler { id: overPath }
                ToolTip.visible: overPath.hovered && truncated
                ToolTip.delay: 500
                ToolTip.text: text
            }
            Label {
                objectName: "historyFileSize"
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: picker.sizeWords
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.pointSize: Type.caption
                color: Theme.textSecondary
            }
            RowLayout {
                spacing: Type.spacing
                LinkButton {
                    objectName: "trendCopyPath"
                    font.pointSize: Type.caption
                    text: qsTr("Copy path")
                    onClicked: {
                        Clipboard.setText(picker.history.databasePath)
                        runs.close()
                    }
                }
                LinkButton {
                    objectName: "trendShowInFolder"
                    font.pointSize: Type.caption
                    text: qsTr("Show in folder")
                    onClicked: {
                        picker.showInFolderRequested(picker.history.databasePath)
                        runs.close()
                    }
                }
            }
        }
    }
}
