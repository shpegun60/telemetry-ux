// What is asked before a window closes, or the program ends, over the files of a session: edits that are not saved would be lost
// by it, and a copy on its way to the device be cut in the middle. One for each session's files, which FilesPanels.js makes with the first panel that shows them, and that lives as long
// as they do: a panel may be gone by then, or show another session's. It asks in the window that closes. An edit is asked about too where only its tabs are closed and the
// program goes on; a write goes on with it. MIT.
import QtQuick
import QtQuick.Controls
import Telemetry
import Telemetry.UX
import "FilesPanels.js" as Panels

LeaveGuard {
    id: guard
    property TelemetryFiles files: null
    active: !!files && files.used

    // True where nothing is lost now. Else it is asked in this window, and then() is called once that is so, or a person has said that it may be.
    function may(window, then) {
        if (!files || !files.used || !(own.edited() || own.writes()))
            return true
        own.begin(window, true, then)
        return false
    }

    onLeaving: (window, ends) => {
        if (!window || !Panels.mayAsk(files))
            return
        // It is being asked there.
        if (own.asks && own.window === window) {
            guard.hold()
            own.after = true
            return
        }
        if (!(own.edited() && (ends || Panels.lastSeen(files, window))) && !(ends && own.writes()))
            return
        guard.hold()
        own.after = true
        own.begin(window, ends, null)
    }

    readonly property QtObject own: QtObject {
        property var window: null
        property bool ends: false
        property bool asks: false
        // What is done once it may be: what mayClose() was given, each of them; and after them the window that was held.
        property var thens: []
        property bool after: false
        function edited() { return guard.files.opened.modifiedFiles().length > 0 }
        function writes() { return guard.files.writing.length > 0 && !Panels.cuts(guard.files) }

        function begin(window, ends, then) {
            guard.going.stop()
            if (then)
                own.thens = own.thens.concat([then])
            // Asked by another call already, in the same window.
            if (own.asks && own.window === window && (own.ends || !ends))
                return
            guard.unsaved.item?.close()
            guard.cut.item?.close()
            own.window = window
            own.ends = ends
            own.asks = true
            Panels.asksToLeave(guard)
            step()
        }
        // The edits first: what is waited for after them needs nobody.
        function step() {
            if (!asks)
                return
            if (edited()) {
                guard.unsaved.active = true
                guard.unsaved.item.askAll(guard.files.opened, step)
            } else if (ends && writes()) {
                guard.cut.active = true
                guard.cut.item.open()
            } else {
                guard.going.start()
            }
        }
        function stay() {
            asks = after = false
            thens = []
            Panels.settled(guard)
        }
        function go() {
            const all = thens, closes = after
            asks = after = false
            thens = []
            Panels.answered(guard)
            for (const each of all)
                each()
            if (closes)
                guard.go()
            Panels.settled(guard)
        }
    }
    // A turn later: the window may go by it, with the dialog that was answered.
    readonly property Timer going: Timer { interval: 0; onTriggered: if (guard.own.asks) guard.own.go() }
    readonly property Loader unsaved: Loader {
        active: false
        sourceComponent: UnsavedChangesDialog {
            objectName: "filesLeavingEdits"
            parent: guard.own.window ? guard.own.window.Overlay.overlay : null
            onRejected: guard.own.stay()
        }
    }
    readonly property Loader cut: Loader {
        active: false
        sourceComponent: FilesCut {
            files: guard.files
            parent: guard.own.window ? guard.own.window.Overlay.overlay : null
            onDone: guard.own.step()
            onStays: guard.own.stay()
            onCuts: {
                Panels.mayCut(guard.files)
                guard.own.step()
            }
        }
    }
}
