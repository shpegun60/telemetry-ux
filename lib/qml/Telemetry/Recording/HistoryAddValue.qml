// + Value: the values recorded in the run shown, a filter over them, a tick on each
// one plotted; ticking one plots it, unticking takes it off. At most 16. "From another
// run..." goes on from there: a run of the recording, then its values, drawn beside
// this run's curves with the run's start as the chip's suffix; not while every run is
// shown (TR-4), where each value is drawn across them all already. The Telemetry
// Client's Trend has had it since TR-2; the names of its objects are from there. MIT.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

Button {
    id: add
    objectName: "trendAddValue"
    required property var history
    readonly property var plotted: history.traces ? history.traces.plotted : []
    readonly property int limit: 16
    // What the last tick could not do, until the popup closes.
    property string refusal: ""
    // 0: this run's values; 1: the other runs; 2: the values of run `source`,
    // by its key: its index moves as runs come.
    property int stage: 0
    property string sourceKey: ""
    readonly property int source: sourceKey.length > 0 ? history.runs.findIndex(function(run) { return run.key === add.sourceKey }) : -1
    // The runs that can be overlaid: another one, with readings.
    readonly property HistoryRows otherRuns: HistoryRows {
        entries: add.history.runs.filter(function(run, index) { return index !== add.history.runIndex && run.any })
        words: ["title", "detail", "tooltip"]
        view: otherList
        active: values.visible
    }
    flat: true
    focusPolicy: Qt.TabFocus
    text: qsTr("+ Value")
    enabled: history.values.length > 0
    Accessible.name: qsTr("Add a value")
    Accessible.description: tip
    readonly property string tip: qsTr("Add a value recorded in this run (%1 of %2 plotted)").arg(plotted.length).arg(limit)
    ToolTip.visible: hovered && !values.visible
    ToolTip.delay: 700
    ToolTip.text: tip
    onClicked: values.opened ? values.close() : values.open()
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    // The keyboard goes with the stage: to the filter over its values, or to the runs.
    function show(next) {
        refusal = ""
        stage = next
        if (next === 1) {
            otherList.currentIndex = 0
            otherRuns.show()
            otherList.forceActiveFocus(Qt.PopupFocusReason)
        } else {
            filter.forceActiveFocus(Qt.PopupFocusReason)
        }
    }
    function closeList() { values.close() }
    function chooseRun(index) {
        if (index < 0 || index >= otherRuns.model.count)
            return
        sourceKey = otherRuns.keyAt(index)
        show(2)
    }

    HistoryPopup {
        id: values
        objectName: "trendValuePopup"
        y: add.height
        width: Math.min(29 * Type.bodyPixels, (Overlay.overlay ? Overlay.overlay.width : 420) - 2 * Type.padding)
        onOpened: {
            filter.text = ""
            add.show(0)
        }
        contentItem: ColumnLayout {
            spacing: Type.tight
            // Back from the other runs, and which run's values these are.
            RowLayout {
                objectName: "trendOtherHeader"
                visible: add.stage > 0
                Layout.fillWidth: true
                spacing: Type.tight
                Button {
                    objectName: "trendOtherBack"
                    flat: true
                    text: qsTr("‹ Back")
                    Accessible.name: qsTr("Back to the values of this run")
                    onClicked: {
                        filter.text = ""
                        add.show(add.stage === 2 && add.otherRuns.model.count > 1 ? 1 : 0)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: add.stage === 1 ? qsTr("Values from another run")
                        : add.source >= 0 ? add.history.runs[add.source].title : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.bold: true
                    color: Theme.textPrimary
                }
            }
            ListView {
                id: otherList
                objectName: "trendOtherRuns"
                visible: add.stage === 1
                Layout.fillWidth: true
                Layout.preferredHeight: add.stage === 1 ? Math.min(contentHeight, Type.rowHeight * 2 * 8) : 0
                clip: true
                model: add.otherRuns.model
                cacheBuffer: 0 // as below
                activeFocusOnTab: true
                keyNavigationEnabled: true
                Keys.onReturnPressed: add.chooseRun(currentIndex)
                Keys.onEnterPressed: add.chooseRun(currentIndex)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: otherList.contentHeight > otherList.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Other runs of this recording")
                delegate: ItemDelegate {
                    id: other
                    required property string title
                    required property string detail
                    required property string tooltip
                    required property int index
                    objectName: "trendOtherRun_" + index
                    width: ListView.view.width
                    // The run the keys are on has the frame the start card's rows have.
                    highlighted: ListView.isCurrentItem && ListView.view.activeFocus
                    background: Rectangle {
                        implicitHeight: 40 // as the runs of the run picker, Basic's own
                        radius: Type.radius
                        color: other.down ? Theme.statePressed : "transparent"
                        border.width: other.highlighted ? 2 : 0
                        border.color: Theme.focusRing
                    }
                    padding: Type.tight
                    leftPadding: Type.padding
                    contentItem: ColumnLayout {
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: other.title
                            elide: Text.ElideRight
                            color: Theme.textPrimary
                            Accessible.ignored: true
                        }
                        Text {
                            Layout.fillWidth: true
                            text: other.detail
                            elide: Text.ElideRight
                            font.pointSize: Type.caption
                            color: Theme.textMuted
                            Accessible.ignored: true
                        }
                    }
                    Accessible.name: other.title + ", " + other.detail
                    Accessible.description: other.tooltip
                    onClicked: add.chooseRun(other.index)
                }
            }
            TextField {
                id: filter
                objectName: "trendValueFilter"
                Layout.fillWidth: true
                visible: add.stage !== 1
                placeholderText: qsTr("Filter values")
                selectByMouse: true
                Accessible.name: qsTr("Filter the recorded values")
                Keys.onDownPressed: {
                    if (list.currentIndex < 0 && list.count > 0)
                        list.currentIndex = 0
                    list.forceActiveFocus(Qt.TabFocusReason)
                }
            }
            // Before a grey box is pressed in vain.
            Label {
                objectName: "historyValuesFull"
                visible: add.stage !== 1 && add.plotted.length >= add.limit
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: qsTr("%1 values are drawn, the most there can be. Take one off to draw another.").arg(add.limit)
                color: Theme.textPrimary
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "trendValuesSimilar"
                visible: add.stage !== 1 && list.similar
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: qsTr("No recorded value matches. Similar:")
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
            ListView {
                id: list
                objectName: "trendValues"
                visible: add.stage !== 1
                Layout.fillWidth: true
                Layout.preferredHeight: add.stage === 1 ? 0 : Math.ceil(Math.min(contentHeight, Type.rowHeight * 12))
                clip: true
                // One Tab stop however many values: the arrows go through them.
                activeFocusOnTab: true
                keyNavigationEnabled: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
                Accessible.role: Accessible.List
                Accessible.name: add.stage === 2 ? qsTr("Values recorded in the other run") : qsTr("Values recorded in this run")
                model: valueRows.model
                // No rows made ahead: Qt makes those a while later, and looks for one that a new filter has taken away.
                cacheBuffer: 0
                // The filter and the run the rows are of: with others the list begins at its first.
                property string rowsOf: ""
                readonly property var valuesNow: finding.values
                // Nothing is found, and these are only near.
                readonly property bool similar: finding.similar
                readonly property var finding: {
                    // Rows only while the list is shown: every change of what is
                    // plotted makes them again, and a resize fits every row's
                    // path again - work a closed list did for nothing, enough to
                    // hold the Trend's header back from folding in a narrow dock.
                    if (!values.visible)
                        return ({ values: [], similar: false })
                    const text = filter.text.trim()
                    // Another run's values may be read first: they are here when runs says so.
                    const runs = add.history.runs
                    const all = add.stage === 2 && runs.length > 0 ? add.history.valuesOf(add.source) : add.history.values
                    // As the Device tree finds, and with the best match first.
                    const paths = all.map(value => value.path), found = text.length === 0 ? all : PathFind.rows(paths, text).map(at => all[at])
                    if (found.length > 0 || text.length === 0)
                        return ({ values: found, similar: false })
                    const near = PathFind.nearest(paths, text).map(each => all[each.at])
                    return ({ values: near, similar: near.length > 0 })
                }
                HistoryRows {
                    id: valueRows
                    // What the value is called on the graph: another run's carries the run's
                    // start ("measure/Voltage \u00b7 18:02").
                    entries: list.valuesNow.map(function(value) {
                        return { key: value.key !== undefined ? value.key : value.path, path: value.path, states: value.states === true }
                    })
                    words: ["path", "states"]
                    view: list
                    onEntriesChanged: {
                        const of = add.stage + "/" + add.sourceKey + "/" + filter.text
                        if (of === list.rowsOf)
                            return
                        list.rowsOf = of
                        begin()
                        // None of those that are only near is gone to by itself.
                        list.currentIndex = entries.length > 0 && !list.finding.similar ? 0 : -1
                    }
                }
                delegate: CheckBox {
                    id: value
                    required property string key
                    required property string path
                    required property bool states
                    required property int index
                    objectName: "trendValue_" + index
                    width: ListView.view.width
                    focusPolicy: Qt.ClickFocus
                    // Come to by an arrow, it has the frame Tab gives.
                    onActiveFocusChanged: if (activeFocus && focusReason === Qt.OtherFocusReason) focusReason = Qt.TabFocusReason
                    text: path
                    checked: add.plotted.indexOf(key) >= 0
                    enabled: checked || add.plotted.length < add.limit
                    // The path as every panel shows it (NT-1): the prefix muted,
                    // the leaf bright, whole segments dropped when room is short
                    // so that phaseA/H3 and phaseB/H3 still read apart.
                    contentItem: Item {
                        implicitWidth: valuePath.implicitWidth + valuePath.x
                        implicitHeight: valuePath.implicitHeight
                        PathLabel {
                            id: valuePath
                            objectName: "trendValuePath"
                            // The style's box and its gap. Not value.indicator: a
                            // contentItem that reads another deferred part while it
                            // is being made leaves Qt counting a creation that never
                            // ends, warned about when the engine goes.
                            x: Math.max(Type.checkSize, value.implicitIndicatorWidth) + value.spacing
                            width: Math.max(0, parent.width - x)
                            anchors.verticalCenter: parent.verticalCenter
                            font: value.font
                            path: value.path
                            leafColor: value.enabled ? Theme.textPrimary : Theme.textDisabled
                            prefixColor: value.enabled ? Theme.textMuted : Theme.textDisabled
                        }
                    }
                    Accessible.name: key
                    Accessible.description: states ? qsTr("A state, drawn in a lane") : ""
                    onToggled: {
                        if (checked) {
                            const why = add.stage === 2 ? add.history.addFromRun(add.source, path) : add.history.add(path)
                            add.refusal = why
                        } else {
                            add.history.remove(value.key)
                            add.refusal = ""
                        }
                        // The traces say what is plotted, not the click.
                        checked = Qt.binding(() => add.plotted.indexOf(value.key) >= 0)
                    }
                }
            }
            Rectangle {
                visible: add.stage === 0 && !add.history.allRuns
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.outlineVariant
            }
            Button {
                objectName: "trendFromAnotherRun"
                visible: add.stage === 0 && !add.history.allRuns
                Layout.alignment: Qt.AlignLeft
                flat: true
                enabled: add.otherRuns.model.count > 0
                text: qsTr("From another run\u2026")
                Accessible.description: enabled ? qsTr("Plot a value recorded in an earlier run beside this run's")
                                                : qsTr("This recording has no other run with readings")
                onClicked: {
                    // One other run: straight to its values.
                    if (add.otherRuns.model.count === 1) {
                        filter.text = ""
                        add.chooseRun(0)
                    } else {
                        add.show(1)
                    }
                }
            }
            Label {
                objectName: "trendValuesNone"
                visible: add.stage !== 1 && list.count === 0
                Layout.fillWidth: true
                leftPadding: Type.tight
                textFormat: Text.PlainText
                text: add.stage === 2 && filter.text.length === 0 && add.history.busy ? qsTr("Reading the values of that run…")
                    : add.stage === 2 && filter.text.length === 0 && add.history.problem.length > 0 ? add.history.problem
                    : qsTr("No recorded value matches.")
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "trendValueRefusal"
                visible: add.refusal.length > 0
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: add.refusal
                textFormat: Text.PlainText
                color: Theme.warning
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "trendCatalogLimited"
                visible: add.history.catalogLimited
                Layout.fillWidth: true
                leftPadding: Type.tight
                text: add.history.allRuns
                      ? qsTr("Values that only older runs have may be missing here. Choose such a run to see all of its values.")
                      : qsTr("This recording has more than can be listed here; what is missing is still in the file.")
                color: Theme.textMuted
                font.pointSize: Type.caption
                wrapMode: Text.Wrap
            }
        }
    }
}
