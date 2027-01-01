// What is wrong now, errors first. Each problem leaves when its cause does, so there is no Dismiss; what only a
// person can settle, a change that got no answer, has "Put away" as its link.
//
//   TelemetryProblemsPanel { log: dev.log; Layout.fillWidth: true }
//
// - It says its name and folds to one line, the first problem with what mends it; `title: ""` where a page, a
//   tab or a dock says the name already. By itself it is as high as what is in it, one row to eight.
// - What can be done stands on the problem's row, always: the session's own "Connect again", what a
//   TelemetryProblem says (fixText), or what `fixFor` says of a key. "Go to" stands there where it leads somewhere.
// - An opened row says all of its words and its list, and has the second way on where there is one: "Put away".
//
// May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX

ThemedPane {
    id: panel
    objectName: "problemsPanel"
    // A TelemetrySession's `log`, or a TelemetryLog of the program's own.
    property TelemetryLog log: null
    property string title: qsTr("Problems")
    property bool folded: false
    // The window's own words for a problem's link, over the library's:
    //   fixFor: key => key === "session.connection" ? "Reconnect" : ""
    //   onFix: key => connection.retry()
    // Words alone: what a press does is the signal, so nothing runs before it.
    property var fixFor: null
    signal fix(string key)
    // Where the thing is, when the problem does not lead there itself (TelemetryProblem's onGoTo). Without a
    // handler "Go to" is on no row that has no place of its own.
    signal goTo(string key)

    // The keys go into the list, onto its first row where none is open.
    function focusList() {
        list.forceActiveFocus()
        if (list.currentIndex < 0 && list.count > 0)
            list.currentIndex = 0
        // The row, not the link on it that had the keys last.
        if (list.currentItem)
            list.currentItem.forceActiveFocus()
    }

    padding: 0
    background: Rectangle { color: Theme.surfaceWindow }
    implicitWidth: 28 * Type.bodyPixels
    implicitHeight: (own.titled ? header.implicitHeight : 0)
                    + (own.shut ? 0 : Math.min(8 * Type.rowHeight, Math.max(Type.rowHeight, list.contentHeight)))
    Layout.minimumHeight: own.shut ? header.implicitHeight : (own.titled ? header.implicitHeight : 0) + Type.rowHeight
    Layout.maximumHeight: own.shut ? header.implicitHeight : Number.POSITIVE_INFINITY
    SplitView.minimumHeight: Layout.minimumHeight
    SplitView.maximumHeight: Layout.maximumHeight
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Problems, %1").arg(own.counts)

    onVisibleChanged: own.listen()
    Component.onCompleted: {
        own.listen()
        if (!log)
            Listeners.warn(panel, "this panel has no log. Write log: Device.log")
        if (fixFor !== null && typeof fixFor !== "function")
            Listeners.warn(panel, "fixFor is a function that gives the words of a link: fixFor: key => key === \"session.connection\" ? \"Reconnect\" : \"\"")
        else if (fixFor !== null && !Listeners.any(panel, "fix"))
            Listeners.warn(panel, "fixFor has no onFix, so its link does nothing. Write onFix: key => ...")
    }

    QtObject {
        id: own
        readonly property ProblemsModel problems: panel.log ? panel.log.problems : null
        readonly property int total: problems ? problems.count : 0
        readonly property bool titled: panel.title.length > 0
        readonly property bool shut: titled && panel.folded
        // Somebody hears goTo(), as far as can be known when the panel is shown.
        property bool leads: false
        function listen() { leads = Listeners.any(panel, "goTo") }
        readonly property bool offers: leads || panel.fixFor !== null || (!!problems && problems.offers)
        // The source and the time leave the row to the words: below 360 px, and below 480 where a link stands there too.
        readonly property bool narrow: panel.width < 360 || (offers && panel.width < 480)
        readonly property string counts: {
            const errors = problems ? problems.errorCount : 0, warnings = problems ? problems.warningCount : 0
            const words = [errors === 1 ? qsTr("1 error") : errors > 1 ? qsTr("%L1 errors").arg(errors) : "",
                           warnings === 1 ? qsTr("1 warning") : warnings > 1 ? qsTr("%L1 warnings").arg(warnings) : ""]
            return words.filter(part => part.length > 0).join(", ") || qsTr("none")
        }

        // The row of a problem that has just gone has no key.
        function windowsWord(key) { return key && typeof panel.fixFor === "function" ? panel.fixFor(key) || "" : "" }
        function wordsOf(problem) { return windowsWord(problem.key) || problem.fix || "" }
        function mend(key) { windowsWord(key).length > 0 ? panel.fix(key) : problems.fix(key) }
        function go(problem) { problem.place ? problems.goTo(problem.key) : panel.goTo(problem.key) }
        function copy(rows) { Clipboard.setText(problems.text(rows)) }
        function copyOpenOrAll() {
            if (total > 0)
                copy(list.currentIndex >= 0 ? [list.currentIndex] : [])
        }
    }
    TextMetrics { id: sourceMetrics; font.pointSize: Type.caption; text: qsTr("Connection") }
    TextMetrics { id: sinceMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "00:00:00" }

    contentItem: ColumnLayout {
        spacing: 0

        PanelHeader {
            id: header
            objectName: "problemsHeader"
            readonly property var first: own.shut && own.total > 0 ? own.problems.first : null
            visible: own.titled
            Layout.fillWidth: true
            title: panel.title
            countText: own.total > 0 ? qsTr("%L1").arg(own.total) : ""
            open: !panel.folded
            onFoldRequested: panel.folded = !panel.folded

            ToolIcon {
                visible: !!header.first
                Layout.preferredWidth: Type.iconSize
                Layout.preferredHeight: Type.iconSize
                name: header.first && header.first.severity >= 2 ? "error" : "warning"
                color: header.first && header.first.severity >= 2 ? Theme.error : Theme.warning
            }
            Label {
                objectName: "problemsFirst"
                Layout.fillWidth: true
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: header.first ? Theme.textPrimary : Theme.textMuted
                font.pointSize: header.first ? Type.body : Type.caption
                text: header.first ? header.first.text : own.shut ? qsTr("none") : ""
            }
            LinkButton {
                objectName: "problemsFirstFix"
                visible: text.length > 0
                font.pointSize: Type.caption
                tint: Theme.textPrimary
                text: header.first ? own.wordsOf(header.first) : ""
                onClicked: own.mend(header.first.key)
            }
            IconToolButton {
                objectName: "problemsCopy"
                visible: !own.shut
                iconName: "copy"
                text: list.currentIndex >= 0 ? qsTr("Copy the open problem") : qsTr("Copy all problems")
                shortcutText: qsTr("Ctrl+C")
                enabled: own.total > 0
                onClicked: own.copyOpenOrAll()
            }
        }

        ListView {
            id: list
            objectName: "problemsList"
            visible: !own.shut
            Layout.fillWidth: true
            Layout.fillHeight: true
            Accessible.role: Accessible.List
            Accessible.name: panel.Accessible.name
            clip: true
            model: own.problems
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            currentIndex: -1
            ScrollBar.vertical: ScrollBar { id: bar }
            // The keys go with the row, from a link on the one before too.
            onCurrentItemChanged: if (activeFocus && currentItem) currentItem.forceActiveFocus()

            Keys.onReturnPressed: if (currentItem && currentItem.place) own.go(currentItem.model)
            Keys.onEnterPressed: if (currentItem && currentItem.place) own.go(currentItem.model)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home && count > 0)
                    currentIndex = 0
                else if (event.key === Qt.Key_End && count > 0)
                    currentIndex = count - 1
                else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C)
                    own.copyOpenOrAll()
                else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                    if (currentItem)
                        menu.popupFor(currentItem, 16, currentItem.height)
                } else
                    return
                event.accepted = true
            }

            delegate: ProblemRow {
                id: problem
                narrow: own.narrow
                lists: own.problems.lists
                fix: own.wordsOf(model)
                place: model.place || own.leads
                edge: bar.visible && bar.size < 1 ? bar.width : 0
                sourceWidth: Math.ceil(sourceMetrics.advanceWidth) + 4
                sinceWidth: Math.ceil(sinceMetrics.advanceWidth) + 4
                also: model.also ?? ""
                onMended: own.mend(model.key)
                onOtherwise: own.problems.also(model.key)
                onWent: own.go(model)
                onMenuAsked: (x, y) => menu.popupFor(problem, x, y)
            }

            Label {
                objectName: "problemsEmpty"
                parent: list
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 2 * Type.padding)
                visible: list.count === 0
                color: Theme.textMuted
                elide: Text.ElideRight
                text: own.problems ? qsTr("No problems.") : qsTr("This panel has no log. Write log: Device.log")
            }
        }
    }

    Menu {
        id: menu
        objectName: "problemsMenu"
        property string key
        property string fix
        property string also
        property bool place
        property bool ownPlace
        property string openText
        function popupFor(row, x, y) {
            key = row.model.key
            fix = row.fix
            also = row.also
            place = row.place
            ownPlace = row.model.place
            openText = own.problems.text([row.index])
            // Of the list, not of the row, which goes when the problem does (TelemetryLogPanel).
            const at = row.mapToItem(list, x, y)
            popup(list, at.x, at.y)
        }
        MenuItem {
            objectName: "problemMenuGoTo"
            visible: menu.place
            enabled: visible
            height: visible ? implicitHeight : 0
            text: qsTr("&Go to\tEnter")
            font.bold: true
            onTriggered: own.go({ key: menu.key, place: menu.ownPlace })
        }
        MenuItem {
            objectName: "problemMenuFix"
            visible: menu.fix.length > 0
            enabled: visible
            height: visible ? implicitHeight : 0
            text: menu.fix
            onTriggered: own.mend(menu.key)
        }
        MenuItem {
            objectName: "problemMenuAlso"
            visible: menu.also.length > 0
            enabled: visible
            height: visible ? implicitHeight : 0
            text: menu.also
            onTriggered: own.problems.also(menu.key)
        }
        MenuSeparator {
            visible: menu.place || menu.fix.length > 0
            height: visible ? implicitHeight : 0
        }
        MenuItem {
            objectName: "problemCopy"
            text: qsTr("&Copy\tCtrl+C")
            enabled: menu.openText.length > 0
            onTriggered: Clipboard.setText(menu.openText)
        }
        MenuItem {
            objectName: "problemCopyAll"
            text: qsTr("Copy &all")
            onTriggered: own.copy([])
        }
        onClosed: list.forceActiveFocus()
    }
}
