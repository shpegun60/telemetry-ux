// The files a device has, as a tree of its own paths, with Download, and what is downloaded under it:
//
//   TelemetryFilesPanel { files: Device.files }
//
// - A double click opens a file where a TelemetryFilesTabs of the same files is in the program, and else asks where to
//   save it. Several can be chosen.
// - In one row with those tabs it gives way where the row is too narrow for both: the list is the first of the tabs then,
//   with all that was chosen and folded in it, and comes back by itself.
// - Its name folds it to one line, what is downloaded or went wrong last; in a row it does not, where that gives nobody room.
// - Neither a width nor a height has to be written. Layout.preferredWidth is the list's share of a row.
//
// May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

ThemedPane {
    id: panel
    objectName: "filesPanel"
    // A TelemetrySession's `files`.
    property TelemetryFiles files: null
    property string title: qsTr("Files")
    property bool folded: false

    visible: own.roomy
    padding: 0
    // Beside its tabs a line at the edge parts the two; elsewhere a panel has no frame.
    rightPadding: own.beside ? 1 : 0
    background: Rectangle {
        color: Theme.surfaceWindow
        Rectangle {
            visible: own.beside
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: 1
            color: Theme.outlineVariant
        }
    }
    implicitWidth: 25 * Type.bodyPixels
    implicitHeight: own.shut ? header.implicitHeight : header.implicitHeight + 8 * Type.rowHeight
    // Said here, so that the line in a program is one: beside its tabs it has its width and no more, else all there is. It may be
    // less: a page that is not to be seen is not laid out, and would hold its window open at the width of both.
    Layout.fillWidth: true
    Layout.maximumWidth: own.beside ? own.wanted : Number.POSITIVE_INFINITY
    Layout.fillHeight: !own.shut
    Layout.minimumWidth: 14 * Type.bodyPixels
    Layout.minimumHeight: own.shut ? header.implicitHeight : header.implicitHeight + 3 * Type.rowHeight
    Layout.maximumHeight: own.shut ? header.implicitHeight : Number.POSITIVE_INFINITY
    SplitView.minimumWidth: Layout.minimumWidth
    SplitView.minimumHeight: Layout.minimumHeight
    SplitView.maximumHeight: Layout.maximumHeight
    Accessible.role: Accessible.Pane
    Accessible.name: title.length > 0 ? title : qsTr("Files")

    Component.onCompleted: {
        Panels.enterList(own)
        if (!files)
            Listeners.warn(panel, "this panel was not told whose files to show. Write files: Device.files")
    }
    Component.onDestruction: {
        own.whole = false
        Panels.leave(own)
    }
    // Once the window is made: a page that is not to be seen is hidden by then, and whoever hears a signal may stand below in
    // the program. Timers of the panel's own, not Qt.callLater: they go with it.
    Timer {
        interval: 0
        running: true
        onTriggered: {
            own.whole = true
            own.wake()
        }
    }
    Timer { id: entering; interval: 0; onTriggered: own.enter() }
    Keys.onPressed: event => {
        const run = own.takes(event)
        event.accepted = run !== null
        if (run)
            run()
    }
    Keys.onShortcutOverride: event => event.accepted = own.takes(event) !== null

    QtObject {
        id: own
        // Said by FilesPanels.js: the tabs of these files stand in the same row, or anywhere; this panel asks the questions.
        property bool withTabs: false
        property bool opened: false
        property bool asks: false
        // The tabs that have the list now.
        property var lentTo: null

        readonly property TelemetryFiles files: panel.files
        readonly property var row: panel.parent
        // Its window is open; and it is in front there. `visible` alone stays true in a window that is closed.
        readonly property var window: panel.Window.window
        readonly property bool there: !!window && panel.Window.visibility !== Window.Hidden
        readonly property bool seen: there && panel.visible
        // This very window has the keys. Not `active`: that is true as well for the window it belongs to.
        readonly property bool active: !!panel.Window.activeFocusItem
        property int touched: 0
        readonly property bool mayAsk: true
        onActiveChanged: if (active) Panels.touch(window)
        onThereChanged: Panels.look()
        readonly property bool minimal: panel.Window.visibility === Window.Minimized
        onMinimalChanged: Panels.look()
        readonly property Item pane: panel
        readonly property Item area: loaded.item
        // The parent is looked at, and no attached property: a panel that asks for SplitView.view outside of one is
        // told off in the program's output.
        readonly property bool inRow: row instanceof RowLayout || (row instanceof GridLayout && row.columns > 1)
                                      || (!!row && row.parent instanceof SplitView && row.parent.orientation === Qt.Horizontal)
        readonly property bool beside: inRow && withTabs
        // By the width of the row, never by one that a panel has at the moment: that would swing.
        readonly property bool roomy: !beside || row.width >= wanted + 24 * Type.bodyPixels
        readonly property real wanted: panel.Layout.preferredWidth > 0 ? panel.Layout.preferredWidth : panel.implicitWidth
        readonly property bool shut: panel.title.length > 0 && panel.folded && !beside
        readonly property bool keeps: !!files && (files.folder.length > 0 || heard)
        property bool heard: false
        // Nothing is read from the device before the list is to be seen.
        property bool used: false
        property bool whole: false
        function wake() {
            if (!whole)
                return
            heard = !!files && Listeners.any(files, "folderWanted")
            if (!!files && (lentTo ? lentTo.slot.visible : panel.visible && !shut))
                used = true
        }
        onShutChanged: wake()
        onFilesChanged: {
            Panels.guardOf(files)
            Panels.look()
            wake()
        }
        onRowChanged: Panels.look()
        onSeenChanged: {
            Panels.look()
            wake()
        }

        // The list goes with all that is folded, chosen and scrolled in it, and takes the keys along.
        function lend(tabs) {
            if (tabs === lentTo)
                return
            const keys = !!area && area.activeFocus, before = lentTo
            lentTo = tabs
            loaded.parent = tabs ? tabs.slot : slot
            if (tabs)
                tabs.listCame(own, keys)
            if (before)
                before.listWent(keys)
            wake()
            if (keys && whole)
                entering.start()
        }
        // F6 to the tabs. And beside tabs the keys that close them are not the window's here either: one Ctrl+W more than there
        // are files would close the program.
        function takes(event) {
            const tabs = Panels.near(Panels.tabsOf(files), own)
            const control = !!(event.modifiers & Qt.ControlModifier), alt = !!(event.modifiers & Qt.AltModifier)
            if (!tabs || alt)
                return null
            if (event.key === Qt.Key_F6 && !control)
                return () => Panels.go(tabs, own)
            if (event.key === Qt.Key_W && control && tabs.window === window)
                return () => { if (event.modifiers & Qt.ShiftModifier) tabs.closeAll() }
            return null
        }
        function enter() {
            if (area)
                area.enter()
        }
        function choose(path) {
            if (area)
                area.view.choose(path)
        }
    }

    contentItem: ColumnLayout {
        spacing: 0
        PanelHeader {
            id: header
            objectName: "filesHeader"
            Layout.fillWidth: true
            title: panel.title
            open: !panel.folded
            foldable: !own.beside
            onFoldRequested: panel.folded = !panel.folded
            FilesLastLine {
                visible: own.shut
                Layout.fillWidth: true
                files: panel.files
                onPressed: panel.folded = false
            }
            // By its name what Download would take, beside its picture.
            Label {
                id: summary
                objectName: "filesSummary"
                visible: !own.shut
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                font.pointSize: Type.caption
                color: Theme.textSecondary
                readonly property var model: own.area ? own.area.view.files : null
                readonly property int chosen: model ? model.selectedCount : 0
                // selectedCount itself: another one may be chosen and it is still one.
                text: !model || model.selectedCount === 0 ? "" : chosen > 1 ? qsTr("%L1 selected, %2").arg(chosen).arg(model.formatSize(model.selectedBytes))
                    : model.selectedReadable === 0 ? qsTr("cannot be read") : Panels.nameOf(model.selectedFiles()[0].path)
            }
            FilesTools { visible: !own.shut; view: own.area ? own.area.view : null }
        }
        Item {
            id: slot
            visible: !own.shut && !!panel.files
            Layout.fillWidth: true
            Layout.fillHeight: true
            Loader {
                id: loaded
                anchors.fill: parent
                active: own.used && !!panel.files
                sourceComponent: FilesArea { files: panel.files; opens: own.opened && own.keeps }
            }
        }
        Item {
            visible: !panel.files
            Layout.fillWidth: true
            Layout.fillHeight: true
            FilesUnset {
                anchors.centerIn: parent
                width: parent.width - 2 * Type.groupSpacing
                type: "TelemetryFilesPanel"
            }
        }
    }
    // Esc gives the keys back to where they were; into the list, where that is nowhere.
    FilesQuestion {
        files: panel.files
        asks: own.asks
        onClosed: back.restart()
        onRefused: words => {
            // Once: over the files where they are on show, else over the list.
            const tabs = Panels.near(Panels.tabsOf(panel.files), own)
            if (tabs)
                tabs.refused(words)
            else
                own.area?.say(words, "", null)
        }
    }
    Timer {
        id: back
        interval: 20
        onTriggered: if (Panels.keysFree(panel, panel.Window.activeFocusItem)) own.enter()
    }
}
