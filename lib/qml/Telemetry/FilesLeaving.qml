// What is asked before a window closes, or the program ends, over the files of a panel: edits that are not saved would be lost
// by it, and a copy on its way to the device be cut in the middle. Of all the panels of these files one asks, in the window
// that closes. An edit is asked about too where only its tabs are closed and the program goes on; a write goes on with it. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

Item {
    id: leaving
    property TelemetryFiles files: null
    // The panel's object in FilesPanels.js.
    property var panel: null
    visible: false

    // True where nothing is lost now. Else it is asked, and then() is called once that is so, or a person has said that it may be.
    function may(then) {
        if (!files || !files.used || !(own.edited() || own.writes()))
            return true
        own.begin(leaving.Window.window, true, then)
        return false
    }

    LeaveGuard {
        id: guard
        active: !!leaving.files && leaving.files.used
        onLeaving: (window, ends) => {
            if (!window || Panels.leaver(leaving.files, window) !== leaving.panel)
                return
            // It is being asked there.
            if (own.asks && own.window === window) {
                guard.hold()
                return
            }
            if (!(own.edited() && (ends || Panels.lastSeen(leaving.files, window))) && !(ends && own.writes()))
                return
            guard.hold()
            own.begin(window, ends, () => guard.go())
        }
    }
    QtObject {
        id: own
        property var window: null
        property bool ends: false
        property var then: null
        readonly property bool asks: then !== null
        function edited() { return leaving.files.opened.modifiedFiles().length > 0 }
        function writes() { return leaving.files.writing.length > 0 && !Panels.cuts(leaving.files) }

        function begin(window, ends, then) {
            going.stop()
            unsaved.item?.close()
            cut.item?.close()
            own.window = window
            own.ends = ends
            own.then = then
            Panels.asksToLeave(leaving)
            step()
        }
        // The edits first: what is waited for after them needs nobody.
        function step() {
            if (!asks)
                return
            if (edited()) {
                unsaved.active = true
                unsaved.item.askAll(leaving.files.opened, step)
            } else if (ends && writes()) {
                cut.active = true
                cut.item.open()
            } else {
                going.start()
            }
        }
        function stay() {
            then = null
            Panels.settled(leaving)
        }
        function go() {
            const run = then
            then = null
            Panels.answered(leaving)
            run()
            Panels.settled(leaving)
        }
    }
    // A turn later: the window may go by it, with the dialog that was answered.
    Timer { id: going; interval: 0; onTriggered: if (own.asks) own.go() }
    Loader {
        id: unsaved
        active: false
        sourceComponent: UnsavedChangesDialog {
            objectName: "filesLeavingEdits"
            parent: own.window ? own.window.Overlay.overlay : null
            onRejected: own.stay()
        }
    }
    Loader {
        id: cut
        active: false
        sourceComponent: FilesCut {
            files: leaving.files
            parent: own.window ? own.window.Overlay.overlay : null
            onDone: own.step()
            onStays: own.stay()
            onCuts: {
                Panels.mayCut(leaving.files)
                own.step()
            }
        }
    }
}
