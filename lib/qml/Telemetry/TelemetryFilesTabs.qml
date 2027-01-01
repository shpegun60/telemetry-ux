// The files that are opened from a device's list, a tab for each; and the list itself as the first tab where no
// TelemetryFilesPanel of the same files is to be seen, so in a small window this one line has all:
//
//   TelemetryFilesTabs { files: Device.files }
//
// - The tab with the mark, the file that is shown, the file a key acts on and the one chosen in the list are always one.
// - The device's file never takes the place of a copy that was changed on this computer: it opens beside it, and a line
//   over it has the two ways on.
// - What is kept of a file, as the device had it before and as somebody wrote it there, is looked at from its menu, and made the copy again.
// - Where the session allows changes a copy is changed here too, and written to the device: Edit, Save and Write on its line.
//   Its window asks before it closes over edits that are not saved, or in the middle of a write.
// - Ctrl+Tab goes round and Ctrl+W closes while the keys are in here; F6 goes to the list and back.
// - `current` is the FileViewer in front, null while there is none.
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
    objectName: "fileTabs"
    // A TelemetrySession's `files`.
    property TelemetryFiles files: null
    // The list as the first tab, by itself. False in a window that shows it elsewhere, also while it is out of sight.
    property bool listShown: !!files && !own.listSeen
    // Download and the three dots on the file's own line. False where the window has a toolbar for a file: the menu of a tab
    // has Discard and Restore then, and no Download, which is the list's there.
    property bool toolsShown: true
    // Ctrl+Tab while the keys are in here. False where the window has it from everywhere, with step().
    property bool takesTabKeys: true
    // Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z in a file whose bytes were changed here, and Undo in its menu. False in a window that has an Undo of its own.
    property bool takesUndoKey: toolsShown
    // The window for what is asked first. False where the program answers `asked()` with one of its own, and asks itself before it closes.
    property bool questionsShown: true
    readonly property FileViewer current: { void own.turn; return own.pageAt(own.at)?.viewer ?? null }
    // A row of a file leads to its endpoint, as FileViewer says it; Write to the device… in the menu of a tab; and a program of
    // one's own from a descriptor. Each is offered only where it is heard.
    signal endpointRequested(string path, string place)
    signal writeRequested()
    signal programRequested(string localFile)
    // Why the file in front is not to be written now, for a program that hears writeRequested() and writes by itself: the item of the menu is grey then.
    // Where nobody hears it, and the session allows changes, the copy is written here, and the reason is files.writeBlocked.
    property string writeBlocked: ""

    // For a window with keys, menus and a project of its own. The files are said by their places on this computer.
    // The FileViewers, in the order of the tabs; and the one of a file, null where it is not open.
    function viewers() {
        void own.turn
        const all = []
        for (let row = 0; row < pages.count; ++row)
            all.push(pages.itemAt(row).viewer)
        return all
    }
    function viewerOf(file) { return viewers()[own.opened ? own.opened.rowOf(file) : -1] ?? null }
    // The tab of a file comes to the front, and the keys go into it; false where it is not open.
    function show(file) {
        const row = own.opened ? own.opened.rowOf(file) : -1
        if (row < 0)
            return false
        own.at = row
        own.pageAt(row).viewer.focusContent()
        going.restart()
        return true
    }
    // The tab after the one in front, or before it by -1, and round.
    function step(by) { own.step(by) }
    // The file in front to the device, as the button on its line has it, for a window with a toolbar of its own: asked about first. And why not now, "" where it can go; "" too
    // where the session allows no changes, for then nothing here speaks of it.
    function write() { if (current) own.write(current.content) }
    readonly property string whyNotWrite: current && files && files.writes ? own.whyNot(current.content) : ""
    // Closes the tabs of these files, once all that is not saved in them was asked about in one question.
    function close(files) { own.close(files) }
    // For a program that ends in a way of its own, by Qt.exit() for one, which asks nobody: true where nothing is lost by it now, no edits and no copy on its
    // way to the device. Else that is asked first, and then() called once it may be. A window that closes, and Qt.quit(), need no call.
    function mayClose(then) { return Panels.guardOf(files)?.may(panel.Window.window, then) ?? true }

    padding: 0
    background: Rectangle { color: Theme.surfaceWindow }
    implicitWidth: 40 * Type.bodyPixels
    implicitHeight: 20 * Type.rowHeight
    Layout.fillWidth: true
    Layout.fillHeight: true
    // What it needs beside the list; the rest of a row is its own.
    Layout.preferredWidth: 24 * Type.bodyPixels
    Layout.minimumWidth: 14 * Type.bodyPixels
    Layout.minimumHeight: 6 * Type.rowHeight
    SplitView.fillWidth: true
    SplitView.fillHeight: true
    SplitView.minimumWidth: Layout.minimumWidth
    SplitView.minimumHeight: Layout.minimumHeight
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Files opened")

    Component.onCompleted: {
        Panels.enterTabs(own)
        if (!files)
            Listeners.warn(panel, "this panel was not told whose files to show. Write files: Device.files")
    }
    Component.onDestruction: Panels.leave(own)
    // Timers of the panel's own, not Qt.callLater: they go with it. The first once the window is made: the list beside may
    // stand below in the program, and so may whoever hears a signal.
    Timer {
        interval: 0
        running: true
        onTriggered: {
            own.whole = true
            own.wake()
        }
    }
    Timer { id: agreeing; interval: 0; onTriggered: own.agree() }
    Timer { id: looking; interval: 0; onTriggered: own.look() }
    Timer { id: showing; interval: 0; onTriggered: if (own.at >= 0) strip.show(tabs.itemAt(own.at)) }
    Timer {
        id: earlierOver
        property string place: ""
        interval: 0
        onTriggered: {
            const of = place
            place = ""
            earlier.look(of, own.pageAt(own.opened ? own.opened.rowOf(of) : -1)?.content?.called ?? Panels.nameOf(of))
        }
    }
    // The tab that somebody pressed something in goes a turn later.
    Timer {
        id: leaving
        property string place: ""
        interval: 0
        onTriggered: {
            const row = own.opened ? own.opened.rowOf(place) : -1
            if (row >= 0)
                own.opened.close(row)
        }
    }
    Timer {
        id: reopening
        property string place: ""
        property string path: ""
        interval: 0
        onTriggered: own.opened.open(place, path)
    }
    QtObject {
        id: own
        // Said by FilesPanels.js: a list of these files is to be seen; this panel asks the questions.
        property bool listSeen: false
        property bool asks: false
        property var opened: null

        readonly property TelemetryFiles files: panel.files
        readonly property var row: panel.parent
        // Its window is open; and it is in front there. `visible` alone stays true in a window that is closed.
        readonly property var window: panel.Window.window
        readonly property bool there: !!window && panel.Window.visibility !== Window.Hidden
        readonly property bool seen: there && panel.visible
        // This very window has the keys. Not `active`: that is true as well for the window it belongs to.
        readonly property bool active: !!panel.Window.activeFocusItem
        property int touched: 0
        readonly property bool mayAsk: panel.questionsShown
        onMayAskChanged: {
            if (mayAsk)
                Panels.guardOf(files)
            Panels.look()
        }
        onActiveChanged: if (active) Panels.touch(window)
        onThereChanged: Panels.look()
        readonly property bool minimal: panel.Window.visibility === Window.Minimized
        onMinimalChanged: Panels.look()
        readonly property Item slot: listSlot
        // The list of the panel beside, while it has no room there.
        property var lender: null

        // The file in front; -1 is the list, or nothing. Nothing else says which.
        property int at: -1
        // Where the keys go back to from the list.
        property int last: 0
        // The pages are others now.
        property int turn: 0
        readonly property int count: { void turn; return opened ? opened.count : 0 }
        readonly property int least: panel.listShown ? -1 : 0
        readonly property bool wide: panel.width >= 36 * Type.bodyPixels
        // Not where a window has room of its own for the words at the foot.
        readonly property bool low: panel.toolsShown && panel.height < 12 * Type.rowHeight
        property bool keeps: false
        property bool points: false
        property bool writes: false
        // Written here: by files.write(), which asks.
        readonly property bool offers: !writes && !!panel.files && panel.files.writes
        // The file that was ordered last, and on which connection: the next one may have another device's of the same path. And that its reason may be another by now.
        property string ordered: ""
        property string orderedCopy: ""
        property int orderedOn: 0
        property int asked: 0
        // Of this very copy: another device may be there, with a copy of its own at the same path.
        function whyNot(content) {
            if (!content || content.devicePath.length === 0)
                return ""
            void [asked, content.modified, content.referenceDiffers, content.loaded]
            return files.whyNotWrite(content.devicePath, false, content.localFile)
        }
        function write(content) {
            notice.close()
            ordered = content.devicePath
            orderedCopy = content.localFile
            orderedOn = files.connectionNumber
            say(files.write(content.devicePath, content.localFile))
        }
        // What stands of a write that did not end well is another by now.
        property int troubled: 0
        function goOn(trouble, way) {
            notice.close()
            say(files.goOn(trouble.id, way))
        }
        function refused(words) { notice.say(words, "", null, { failed: true }) }
        property bool programs: false
        // What each file is beside the others, by its place on this computer; and what runs has moved on.
        property var facts: ({})
        property int tick: 0

        property bool whole: false
        property bool turning: false

        // Nothing is read from the device before the panel is to be seen. Where the files are in use already the tabs are there
        // out of sight too: a file is opened in front, and a window can keep how each was looked at.
        function wake() {
            if (turning)
                return
            if (files && files.used)
                opened = files.opened
            if (!whole)
                return
            keeps = !!files && (files.folder.length > 0 || Listeners.any(files, "folderWanted"))
            points = Listeners.any(panel, "endpointRequested")
            writes = Listeners.any(panel, "writeRequested")
            programs = Listeners.any(panel, "programRequested")
            if (panel.visible && files) {
                opened = files.opened
                ownList.used = ownList.used || listSlot.visible
            }
        }
        onFilesChanged: {
            if (mayAsk)
                Panels.guardOf(files)
            // The tabs of the others go first: what comes to sight by that asks for the new ones too early.
            turning = true
            opened = null
            at = -1
            turning = false
            Panels.look()
            wake()
        }
        onRowChanged: Panels.look()
        onSeenChanged: {
            Panels.look()
            wake()
        }
        onAtChanged: {
            if (at >= 0)
                last = at
            agree()
        }
        function pageAt(row) { return row >= 0 && row < pages.count ? pages.itemAt(row) : null }
        function tabAt(row) { return row < 0 ? listTab : tabs.itemAt(row) }
        function fileAt(row) { return pageAt(row)?.content?.localFile ?? "" }

        // The choice in the list follows the file in front, and its tab is in sight.
        function agree() {
            const page = pageAt(at)
            if (!page)
                return
            look()
            strip.show(tabs.itemAt(at))
            // The list is of the device that is there: of another one's file it has none, though it may have one of the same path.
            const path = files.available && !own.facts[page.content.localFile]?.here ? "" : page.content.devicePath
            for (const other of Panels.listsOf(files))
                other.choose(path)
            if (ownList.item)
                ownList.item.view.choose(path)
            // In a window with a list of its own over the same files, of a file that is in it.
            else if (Panels.listsOf(files).length === 0 && page.reloadable && files.list.selectedCount <= 1)
                files.list.selectOnly(files.list.indexOfPath(page.content.devicePath))
            const facts = own.facts[page.content.localFile]
            if (facts && (page.kept.is || facts.beside && facts.changed !== 0) && !page.told) {
                page.told = true
                panel.Accessible.announce(page.kept.is ? page.kept.words : noteOf(facts, page.content.localFile))
            }
        }
        function look() {
            const all = {}
            for (let row = 0; opened && row < pages.count; ++row) {
                const local = fileAt(row)
                if (local.length > 0)
                    all[local] = files.factsOf(local)
            }
            facts = all
        }
        // Of the device's file beside a copy: what is another in the copy, by its values where that can be seen at once. And that
        // the copy may be another device's, where this one does not say which one it is.
        // One that is kept of before: when the device had it; of what a person wrote, that the device has another one since. Then what is another in the copy.
        function keptOf(facts, place) {
            if (!facts.yours && (!facts.beside || facts.latest))
                return { is: false, same: false, words: "" }
            const it = files.difference(place), values = Panels.differs(it, true)
            const at = facts.yours ? "" : Panels.exactTime(timeOf(place))
            return { is: true, same: it.same === true,
                     words: (facts.wasCopy ? qsTr("Your copy was this before you made another one of it.") : facts.yours ? qsTr("You wrote this to the device, and the device has another one now.") : at.length > 0 ? qsTr("The device had this at %1.").arg(at) : qsTr("The device had this before."))
                            + (it.same ? " " + qsTr("Your copy on this computer is the same.") : values.length > 0 ? " " + values + "." : "") }
        }
        // The place of the copy that something kept belongs to.
        function homeOf(place) { return place.replace(/\/(device|your) versions\/[^\/]*\//, "/") }
        // The one that this was said of last, until it is saved or taken back.
        property var taken: null
        property string takenWords: ""
        function timeOf(place) { return files.versionsOf(place).find(each => each.file === place)?.at ?? null }
        function openEarlier(place) {
            const row = opened.open(place)
            if (row < 0)
                return
            at = row
            toFront()
        }
        // It is the copy's bytes now, not saved, and its own tab has nothing more to say.
        function takeBack(place, facts) {
            notice.close()
            if (!files.takeBack(place)) {
                say(false)
                return
            }
            openCopy({ copy: facts.now ?? facts.copy, path: facts.path })
            const viewer = panel.current, history = viewer.content.history, step = history.undoSerial
            // Made the copy over edits that were not saved, it can be what the disk has.
            notice.say((facts.wasCopy ? qsTr("Your copy is what it was before.") : facts.yours ? qsTr("Your copy is what you wrote before.") : qsTr("Your copy is what the device had before."))
                       + (viewer.content.modified ? " " + qsTr("It is not saved yet.") : ""),
                       qsTr("Undo"), () => { if (history.undoSerial === step) viewer.undo(true) })
            taken = viewer.content
            takenWords = notice.said
            leaving.place = place
            leaving.start()
        }
        function noteOf(facts, place) {
            const it = files.difference(place)
            if (it.same)
                return qsTr("This is the device's file, and your copy on this computer is the same.")
            return differenceOf(facts, it) + (facts.unsure ? " " + facts.unsure : "")
        }
        function differenceOf(facts, it) {
            const values = Panels.differs(it)
            if (values.length > 0)
                return qsTr("This is the device's file.") + " " + values + ". " + qsTr("Your copy on this computer stays as it is.")
            return facts.changed < 0 ? qsTr("This is the device's file. A copy that was here before stays as it is.")
                 : facts.changed === 1 ? qsTr("This is the device's file. Your copy on this computer has 1 changed byte and stays as it is.")
                 : qsTr("This is the device's file. Your copy on this computer has %L1 changed bytes and stays as it is.").arg(facts.changed)
        }
        // A page has come or gone. The file in front stays it; where that one went, the next is.
        function came(row) {
            ++turn
            if (at >= row && row < count - 1)
                ++at
            else if (at < 0 && !panel.listShown)
                at = 0
            agreeing.start()
        }
        function went(row) {
            ++turn
            menu.close()
            if (at > row || at >= count)
                at = at - 1
            if (at < 0 && least === 0 && count > 0)
                at = 0
            last = Math.max(0, Math.min(last, count - 1))
            agreeing.start()
        }

        // ---- the list as the first tab ----
        function listCame(from, keys) {
            lender = from
            if (keys)
                at = -1
        }
        function listWent(keys) {
            lender = null
            if (at < 0 && count > 0)
                at = Math.min(last, count - 1)
        }
        readonly property Item list: lender ? lender.area : ownList.item

        // ---- the keys ----
        // They go with the tab in front, into the list or into the file: at once, for the next key is for where this one has
        // led, and again once it is laid out and a menu that was open has given them back.
        function toFront() {
            go()
            going.restart()
        }
        function go() {
            // Not away from where somebody types, nor out of a dialog: a program may open a file by itself. A dialog or a menu that
            // has closed may have them still.
            const now = panel.Window.activeFocusItem
            let ours = Panels.keysFree(panel, now)
            for (let each = now; each && !ours; each = each.parent)
                ours = each === panel || each === panel.Overlay.overlay && !now.visible || Panels.listsOf(files).some(other => other.pane === each)
            if (!ours)
                return
            if (at >= 0)
                pageAt(at)?.viewer.focusContent()
            else if (panel.listShown)
                list?.enter()
            else
                toList()
        }
        function toList() {
            going.stop()
            const other = Panels.near(Panels.listsOf(files), own)
            if (other)
                Panels.go(other, own)
        }
        // F6, from the list.
        function enter() {
            if (count === 0)
                return
            if (at < 0)
                at = Math.min(last, count - 1)
            toFront()
        }
        function step(by) {
            const all = count - least
            if (all > 0)
                at = least + (at - least + by + all) % all
            toFront()
        }
        // An arrow on the tabs: the next one is in front at once, and the keys stay on the tabs.
        function walk(to) {
            at = Math.max(least, Math.min(count - 1, to))
            going.stop()
            const tab = tabAt(at)
            if (tab)
                tab.forceActiveFocus(Qt.TabFocusReason)
        }
        function tabKey(event) {
            event.accepted = true
            switch (event.key) {
            case Qt.Key_Left: walk(at - 1); break
            case Qt.Key_Right: walk(at + 1); break
            case Qt.Key_Home: walk(least); break
            case Qt.Key_End: walk(count - 1); break
            case Qt.Key_Down: case Qt.Key_Return: case Qt.Key_Enter: case Qt.Key_Space: toFront(); break
            case Qt.Key_Menu: menuOver(at); break
            case Qt.Key_F10:
                event.accepted = !!(event.modifiers & Qt.ShiftModifier)
                if (event.accepted)
                    menuOver(at)
                break
            default: event.accepted = false
            }
        }
        // The keys of the file in front, wherever in here they are pressed.
        function takes(event) {
            const control = !!(event.modifiers & Qt.ControlModifier), shift = !!(event.modifiers & Qt.ShiftModifier), alt = !!(event.modifiers & Qt.AltModifier)
            const file = at >= 0
            // Where it leads nowhere it is the window's.
            if (event.key === Qt.Key_F6 && !control && !alt)
                return at < 0 ? (count > 0 ? enter : null) : panel.listShown ? () => { at = -1; toFront() }
                     : Panels.near(Panels.listsOf(files), own) ? toList : null
            if (panel.takesTabKeys && control && !alt && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab))
                return () => step(shift || event.key === Qt.Key_Backtab ? -1 : 1)
            if (control && !alt && event.key === Qt.Key_W)
                return () => close(rows(row => shift || row === at))
            if (!file)
                return null
            if (control && !alt && !shift && event.key === Qt.Key_R)
                return () => readAgain(at)
            if (control && !alt && event.key === Qt.Key_S && (shift || panel.toolsShown))
                return () => shift ? saveShown() : panel.current.edited ? save() : download()
            // A field that somebody types in keeps them for that.
            const back = event.key === Qt.Key_Z && !shift, again = event.key === Qt.Key_Z && shift || event.key === Qt.Key_Y && !shift
            if (panel.takesUndoKey && control && !alt && (back || again)) {
                const history = panel.current.content.history
                return (back ? history.canUndo || history.irreversibleNote.length > 0 : history.canRedo) ? () => panel.current.undo(back) : null
            }
            if (alt && shift && !control && event.key === Qt.Key_C)
                return () => Clipboard.setText(panel.current.shownPath)
            if (alt && shift && !control && event.key === Qt.Key_R)
                return () => showInFolder()
            return null
        }

        // ---- what is done with a file ----
        function save() {
            const viewer = panel.current
            if (viewer.content.modified && !viewer.content.writing)
                viewer.save()
        }
        readonly property string awaitedThen: {
            const all = files ? files.awaiting : []
            return all.length === 0 ? "" : all.length === 1 ? qsTr("Then %1 is read.").arg(files.called(all[0]))
                 : Panels.fill(qsTr("Then %1 is read, and %L2 more."), files.called(all[0]), all.length - 1)
        }
        readonly property string awaitedWords: awaitedThen.length > 0 ? qsTr("Waiting for the device to say who it is.") + " " + awaitedThen : ""
        function nativePlace() {
            const place = fileAt(at)
            return Qt.platform.os === "windows" ? place.replace(/\//g, "\\") : place
        }
        // By their places on this computer: rows move as tabs close, and a tab may go while the question is open.
        function rows(which) {
            const all = []
            for (let row = 0; row < count; ++row)
                if (which(row))
                    all.push(fileAt(row))
            return all
        }
        function close(files) {
            const places = files.filter(place => opened && opened.rowOf(place) >= 0)
            const contentOf = place => pageAt(opened.rowOf(place))?.content ?? null
            const edited = places.filter(place => contentOf(place)?.modified)
            unsaved.ask(Panels.namesOf(edited.map(place => contentOf(place).called), edited), () => {
                for (const place of edited) {
                    const content = contentOf(place), problem = content && content.modified ? content.save() : ""
                    if (problem.length > 0)
                        return problem
                }
                return ""
            }, () => edited.forEach(place => contentOf(place)?.discard()), () => {
                // The question named those that had edits then. Another may have some by now, from another window.
                if (places.some(place => contentOf(place)?.modified)) {
                    close(places)
                    return
                }
                for (const place of places) {
                    const row = opened.rowOf(place)
                    if (row < 0)
                        continue
                    panel.files.transfers.cancelFor(place)
                    opened.close(row)
                }
                toFront()
            })
        }
        function closeAll() { close(rows(() => true)) }
        // In a few words, after "Read-only · ".
        function readOnlyNote(content) {
            return content.readOnlyReason.length === 0 ? ""
                 : content.devicePath === "/telemetry/descriptor.bin" ? qsTr("made by the device's firmware") // untranslated: the connection's
                 : content.devicePath === "/telemetry/identity.bin" ? qsTr("holds the device's name") // untranslated: the connection's
                                                                    : qsTr("one of the connection's own files")
        }
        // The copy, where the device's own file is open beside it.
        function paired(place) { return Object.values(facts).some(each => each.copy === place) }
        function uploads(content) { void tick; return !!content && panel.files.transfers.uploading(content.localFile) }
        // What is shown is from before what is on the disk, and has no edits any more.
        function showAsItIs(content) {
            content.reload()
            looking.start()
        }
        function say(done) {
            if (!done)
                notice.say(files.problem, "", null, { failed: true })
        }
        function readAgain(row) {
            const page = pageAt(row)
            notice.close()
            if (page && page.reloadable)
                say(page.facts.beside ? files.openBeside(page.content.devicePath) : files.open(page.content.devicePath, ""))
        }
        function download() {
            notice.close()
            if (panel.current && panel.current.reloadable)
                ask.ask([{ path: panel.current.content.devicePath, sizeKnown: false }])
        }
        function saveShown() {
            const viewer = panel.current
            if (viewer && viewer.ready && (viewer.changesOffered || viewer.ownBytes))
                viewer.saveCopy()
        }
        function openOutside(place) { Qt.openUrlExternally(files.transfers.urlOfLocalFile(place)) }
        function showInFolder() {
            if (panel.current)
                openOutside(panel.current.content.localFile.replace(/\/[^\/]*$/, ""))
        }
        // The device's version whose copy is replaced: its tab goes when the copy has what it has.
        property string replaced: ""
        function openCopy(facts) {
            // Opened as a file of this computer it has no device's path, and may have edits: that tab, and no second one.
            const there = pageAt(opened.rowOf(facts.copy)), row = opened.open(facts.copy, there ? there.content.devicePath : facts.path)
            if (row < 0)
                return
            at = row
            toFront()
        }
        function shown(file, view, beside) {
            wake()
            const row = opened ? opened.rowOf(file) : -1
            if (row < 0)
                return
            look()
            // To another program goes what a person has changed; the device's file came beside it.
            if (view === "external" && beside && facts[file]?.copy) {
                openCopy(facts[file])
                openOutside(facts[file].copy)
                return
            }
            if (!beside && replaced.length > 0 && facts[replaced]?.copy === file)
                opened.close(opened.rowOf(replaced))
            replaced = ""
            at = opened.rowOf(file)
            const page = pageAt(at)
            if (view === "external")
                page.outside = true
            else if (view.length > 0)
                page.viewer.mode = view
            toFront()
        }
        // Once the menu that it was asked from has gone, and given the keys back.
        function showEarlier(place) {
            earlierOver.place = place
            if (!menu.visible)
                earlierOver.start()
        }
        function menuOver(row, x, y) {
            const tab = row >= 0 ? tabs.itemAt(row) : null
            if (!tab)
                return
            const place = tab.mapToItem(panel, x ?? 0, y ?? tab.height)
            menu.popup(panel, place.x, place.y)
        }
    }
    onListShownChanged: {
        if (!listShown && own.at < 0 && own.count > 0)
            own.at = Math.min(own.last, own.count - 1)
    }
    Connections {
        target: panel.files
        function onOpening(path, file, view, beside) { own.shown(file, view, beside) }
        function onCopiesChanged() { looking.start() }
        function onFolderChanged() { own.wake() }
        function onUsedChanged() { own.wake() }
        // Pressed among the problems, in a list of transfers, or by a button of the program's own.
        function onRefused(why, copy) { notice.say(why, "", null, { failed: true }) }
        // Not replaced after all. And what became of a write that was ordered here, where no list is on show that has it.
        function onFinished(path, problem) {
            if (problem.length > 0)
                own.replaced = ""
            if (path !== own.ordered || panel.files.connectionNumber !== 0 && panel.files.connectionNumber !== own.orderedOn)
                return
            // A question that was put away is no news; and what a line over the file says is said.
            if (problem.length === 0 || own.pageAt(own.opened ? own.opened.rowOf(own.orderedCopy) : -1)?.trouble.id)
                notice.pass()
            else if (problem !== qsTranslate("telemetry::ux::TelemetryFiles", "Cancelled"))
                notice.say(problem, "", null, { failed: true })
        }
        function onWritingChanged() { ++own.asked }
        function onStateChanged() { ++own.asked }
        function onTroubleChanged() { ++own.troubled }
        // Read again, and the device has forgotten what was written to it: the copy is the device's now, and that one lies apart.
        function onVersionKept(path, file) {
            if (own.opened && panel.files.factsOf(file).yours)
                notice.say(qsTr("The device has another %1 than you wrote to it. Yours is kept.").arg(panel.files.called(path)), qsTr("Open yours"), () => own.openEarlier(file), { lasting: true })
        }
    }
    Connections {
        target: own.taken
        function onEditChanged() {
            // Said twice in one step, it is the second time that nobody is there.
            if (!own.taken || own.taken.modified)
                return
            own.taken = null
            if (notice.said === own.takenWords)
                notice.close()
        }
    }
    Connections {
        target: own.opened ? panel.files.transfers : null
        function onSummaryChanged() {
            ++own.tick
            ++own.asked
        }
    }
    Timer {
        id: going
        interval: 20
        onTriggered: own.go()
    }
    // Taken before a window's own keys can, and only while the keys are in here. A Shortcut would not do: with another for
    // the same keys in the window neither is told.
    Keys.onShortcutOverride: event => event.accepted = own.takes(event) !== null
    Keys.onPressed: event => {
        const run = own.takes(event)
        event.accepted = run !== null
        if (run)
            run()
    }

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            objectName: "fileTabsLine"
            visible: !!panel.files && (panel.listShown || own.count > 0)
            Layout.fillWidth: true
            // As high as the list's first line beside it.
            Layout.topMargin: panel.toolsShown ? 2 * Type.tight : 0
            spacing: 0
            FileTab {
                id: listTab
                objectName: "tabFiles"
                visible: panel.listShown
                closable: false
                front: own.at < 0
                text: qsTr("Files")
                // Another tab is in front: what is downloaded, or that it failed.
                suffix: own.at < 0 ? "" : now.runs ? (now.up ? "↑" : "↓") + (now.percent >= 0 ? qsTr(" %L1 %").arg(now.percent) : "") : now.failed ? "⊗" : ""
                alarming: own.at >= 0 && !now.runs && now.failed
                Accessible.name: own.at < 0 ? text : now.runs && now.up ? qsTr("Files, writing to the device") : now.runs ? (now.percent >= 0 ? qsTr("Files, downloading, %L1 percent").arg(now.percent) : qsTr("Files, downloading"))
                               : now.failed ? (now.up ? qsTr("Files, a write failed") : qsTr("Files, a download failed")) : text
                onClicked: {
                    own.at = -1
                    own.toFront()
                }
                Keys.onPressed: event => own.tabKey(event)
                FilesNow { id: now; files: panel.listShown ? panel.files : null }
            }
            // The tabs, moved along where they are too many for the line.
            Flickable {
                id: strip
                objectName: "fileTabsStrip"
                Layout.fillWidth: true
                Layout.preferredHeight: Type.controlHeight
                clip: true
                interactive: contentWidth > width
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: line.width
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Files opened")
                function show(tab) {
                    if (!tab)
                        return
                    const most = Math.max(0, contentWidth - width)
                    contentX = Math.max(0, Math.min(most, tab.x < contentX ? tab.x : tab.x + tab.width > contentX + width ? tab.x + tab.width - width : contentX))
                }
                onWidthChanged: showing.start()
                // A tab may have another word on it by now.
                onContentWidthChanged: showing.start()
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: event => {
                        const by = event.angleDelta.y || event.angleDelta.x
                        strip.contentX = Math.max(0, Math.min(Math.max(0, strip.contentWidth - strip.width), strip.contentX - by / 2))
                    }
                }
                Row {
                    id: line
                    Repeater {
                        id: tabs
                        model: own.opened
                        FileTab {
                            id: tab
                            objectName: "fileTab"
                            required property int index
                            required property string name
                            required property string devicePath
                            required property bool loading
                            required property var content
                            readonly property string place: content ? content.localFile : ""
                            readonly property var facts: own.facts[place] || ({})
                            readonly property string plain: facts.beside || facts.yours ? facts.name : name
                            readonly property bool uploads: own.uploads(content)
                            readonly property bool edited: !!content && content.modified
                            // Of the device, or of this computer alone.
                            readonly property string whole: devicePath.length > 0 ? devicePath : place.replace(/\\/g, "/")
                            // The device's version of this file is open too: said at once, on both.
                            readonly property bool paired: own.paired(place)
                            // Another file of this name: the nearest folder that is not the other's too; of a device's file and one of this
                            // computer alone, whose it is.
                            readonly property string where: {
                                void own.turn
                                for (let row = 0; row < tabs.count; ++row) {
                                    const other = tabs.itemAt(row)
                                    if (!other || other === tab || other.plain !== plain)
                                        continue
                                    // What is kept of this very file says itself what it is.
                                    if ((facts.beside || facts.yours || other.facts.beside || other.facts.yours) && own.homeOf(other.place) === own.homeOf(place))
                                        continue
                                    if (devicePath.length > 0 && other.devicePath.length === 0)
                                        return qsTr("device")
                                    // One path, of two devices.
                                    const same = other.whole === whole
                                    const mine = (same ? place : whole).split("/").reverse(), theirs = (same ? other.place : other.whole).split("/").reverse()
                                    return mine.find((part, at) => at > 0 && part !== theirs[at]) || "/"
                                }
                                return ""
                            }
                            readonly property string whose: !content ? "" : facts.yours ? (own.wide && content.loaded ? qsTr("yours, %1").arg(Panels.timeText(content.savedAt)) : qsTr("yours"))
                                                          : facts.beside && !facts.latest ? (own.wide ? qsTr("before, %1").arg(Panels.timeText(own.timeOf(place))) : qsTr("before")) : facts.beside ? (own.wide && content.loaded ? qsTr("device, %1").arg(Panels.timeText(content.savedAt)) : qsTr("device"))
                                                          : paired ? qsTr("your copy") : ""
                            // Read behind another: how far.
                            readonly property string far: loading && !front && content && content.progress > 0 ? qsTr("%L1 %").arg(Math.round(content.progress * 100)) : ""
                            front: index === own.at
                            reading: loading
                            text: uploads ? qsTr("%1 ↑").arg(plain) : edited || facts.outside ? qsTr("%1 ●").arg(plain) : plain
                            suffix: far.length > 0 ? far : [where, whose].filter(part => part.length > 0).join(", ")
                            // Whoever hears it does not see the folder beside the name: that comes first, and then the rest.
                            spoken: where.length > 0 ? qsTr("%1, in %2").arg(plain).arg(where) : plain
                            Accessible.name: uploads ? qsTr("%1, being written to the device").arg(spoken)
                                           : edited ? qsTr("%1, not saved").arg(spoken) : facts.outside ? qsTr("%1, not the file on the disk").arg(spoken)
                                           : facts.beside && !facts.latest ? qsTr("%1, what the device had before").arg(spoken) : facts.beside ? qsTr("%1, the device's file").arg(spoken) : paired ? qsTr("%1, your copy, changed").arg(spoken)
                                           : facts.wasCopy ? qsTr("%1, what your copy was before").arg(spoken) : facts.yours ? qsTr("%1, what you wrote to the device before").arg(spoken)
                                           : spoken
                            // In a low window the words of the line at the file's foot are here.
                            tip: { void own.turn; const foot = own.low ? own.pageAt(index)?.viewer.footerText ?? "" : ""; return foot.length > 0 ? foot : devicePath.length > 0 ? devicePath : place }
                            onClicked: {
                                own.at = index
                                own.agree()
                                own.toFront()
                            }
                            onCloseAsked: own.close([place])
                            onMenuAsked: (x, y) => {
                                own.at = index
                                own.menuOver(index, x, y)
                            }
                            Keys.onPressed: event => own.tabKey(event)
                        }
                    }
                }
            }
            // The list's tools, at the end of the same line: a line less in a low window.
            FilesTools {
                visible: panel.listShown && own.at < 0
                view: own.list ? own.list.view : null
                Layout.rightMargin: Type.tight
            }
        }
        Rectangle {
            visible: !!panel.files && (panel.listShown || own.count > 0)
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.outlineVariant
        }
        PanelNotice {
            id: notice
            objectName: "fileTabsNotice"
            visible: said.length > 0
            Layout.fillWidth: true
        }
        // Opened before the device has said who it is, with something else in front.
        FileNote {
            objectName: "filesAwaitedLine"
            visible: !!panel.files && panel.files.awaiting.length > 0 && !waits.visible
            Layout.fillWidth: true
            words: own.awaitedWords
            links: [{ text: qsTr("Cancel"), name: "filesAwaitedCancel", run: () => panel.files.cancelAwaiting() }]
        }
        // No StackLayout: that one has a number of its own for what is shown, and moves it as pages go.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Item {
                anchors.fill: parent
                visible: own.at < 0
                Item {
                    id: listSlot
                    objectName: "fileTabsList"
                    anchors.fill: parent
                    visible: panel.listShown
                    // The list beside may have been made while another tab was in front: it is read now.
                    onVisibleChanged: {
                        own.wake()
                        own.lender?.wake()
                    }
                    Loader {
                        id: ownList
                        property bool used: false
                        anchors.fill: parent
                        active: used && panel.listShown && !own.lender && !!own.opened
                        sourceComponent: FilesArea { files: panel.files; opens: own.keeps }
                    }
                }
                FilesUnset {
                    visible: !panel.files
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 2 * Type.sectionSpacing, 30 * Type.bodyPixels)
                    type: "TelemetryFilesTabs"
                }
                // Nothing opened yet.
                ColumnLayout {
                    id: empty
                    visible: !!panel.files && !panel.listShown
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 2 * Type.sectionSpacing, 30 * Type.bodyPixels)
                    spacing: Type.tight
                    Label {
                        id: waits
                        objectName: "fileTabsWaits"
                        visible: !!panel.files && panel.files.awaiting.length > 0
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.textSecondary
                        text: qsTr("Waiting for the device to say who it is")
                    }
                    Label {
                        objectName: "fileTabsEmpty"
                        visible: !waits.visible
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.textSecondary
                        text: own.keeps ? qsTr("Double-click a file in the list to open it here.")
                                        : qsTr("A file is opened from a copy on this computer, and this program keeps none:")
                    }
                    CodeLine {
                        visible: !waits.visible && !own.keeps
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: Type.tight
                        Layout.bottomMargin: Type.tight
                        code: 'files.folder: ""'
                    }
                    Label {
                        objectName: "fileTabsEmptyMore"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pointSize: Type.caption
                        color: waits.visible ? Theme.textSecondary : Theme.textMuted
                        text: waits.visible ? own.awaitedThen : own.keeps ? qsTr("A copy of it stays on this computer.")
                                                                          : qsTr("A double-click in the list asks where to save the file.")
                    }
                    LinkButton {
                        objectName: "fileTabsWaitsCancel"
                        visible: waits.visible
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Cancel")
                        onClicked: panel.files.cancelAwaiting()
                    }
                }
            }
            Repeater {
                id: pages
                model: own.opened
                onItemAdded: index => own.came(index)
                onItemRemoved: index => own.went(index)
                ColumnLayout {
                    id: page
                    required property int index
                    required property var content
                    readonly property alias viewer: viewer
                    readonly property var facts: own.facts[content ? content.localFile : ""] || ({})
                    readonly property bool reloadable: !!facts.here && content.devicePath.length > 0
                    // Another device's than the one that is there, or of none: only its own file takes its place.
                    readonly property bool mine: !!facts.here
                    // Changed here. Not the device's own file beside a copy, nor what lies apart.
                    readonly property bool editable: panel.toolsShown && !!panel.files && panel.files.writes && !facts.beside && !facts.yours
                    readonly property var kept: { void own.facts; return own.keptOf(facts, content ? content.localFile : "") }
                    // A copy may be changed: always in a window with tools of its own, for that one says so.
                    readonly property bool changes: !panel.toolsShown || !!panel.files && panel.files.writes
                    // Said to a screen reader; to be given to another program once it is read; read before, so Cancel leaves it.
                    property bool told: false
                    property bool outside: false
                    property bool before: false
                    anchors.fill: parent
                    visible: index === own.at
                    spacing: 0
                    FileNote {
                        objectName: "fileNote"
                        visible: !!page.facts.latest && page.facts.changed !== 0
                        Layout.fillWidth: true
                        words: visible ? own.noteOf(page.facts, page.content.localFile) : ""
                        links: !visible ? [] : [{ text: qsTr("Open your copy"), name: "fileNoteOpenCopy", run: () => own.openCopy(page.facts) }]
                               .concat(page.mine ? [{ text: qsTr("Replace your copy…"), name: "fileNoteReplace", run: () => {
                                   own.replaced = page.content.localFile
                                   own.say(panel.files.replaceCopy(page.facts.path))
                               } }] : [])
                    }
                    // Kept of before: written to a device that has another one since, or had by it. It lies apart, and can be the copy again.
                    FileNote {
                        objectName: page.facts.yours ? "fileNoteYours" : "fileNoteEarlier"
                        visible: page.kept.is
                        Layout.fillWidth: true
                        words: page.kept.words
                        links: !visible ? [] : (page.changes && !page.kept.same ? [{ text: qsTr("Make it your copy"), name: "fileNoteTakeBack", run: () => own.takeBack(page.content.localFile, page.facts) }] : [])
                               .concat(page.facts.yours ? [{ text: qsTr("Open the device's file"), name: "fileNoteYoursOpen", run: () => own.openCopy({ copy: page.facts.now, path: page.facts.path }) }]
                                                        : [{ text: qsTr("Open your copy"), name: "fileNoteEarlierOpen", run: () => own.openCopy(page.facts) }])
                    }
                    FileNote {
                        objectName: "fileChangedOutside"
                        readonly property bool edited: !!page.content && page.content.modified
                        visible: !!page.facts.outside
                        Layout.fillWidth: true
                        words: (page.facts.downloaded ? qsTr("The device's file was saved over this one.") : qsTr("Another program changed this copy.")) + " "
                               + (edited ? qsTr("Your edits are not saved.") : qsTr("What is shown is from before."))
                        links: edited ? [] : [{ text: qsTr("Show it as it is now"), name: "fileChangedOutsideShow", run: () => own.showAsItIs(page.content) }]
                    }
                    // A write of it that did not end well, and what was found there since. Said once, when it is another; how far a reading is, never.
                    readonly property var trouble: { void own.troubled; return content && panel.files ? panel.files.troubleOf(content.localFile) : ({}) }
                    readonly property string verdict: trouble.words && !trouble.checking ? trouble.words : ""
                    onVerdictChanged: if (visible && own.seen && verdict.length > 0) panel.Accessible.announce(verdict)
                    FileNote {
                        objectName: "fileTrouble"
                        visible: !!page.trouble.id
                        Layout.fillWidth: true
                        severity: page.trouble.error ? 2 : 1
                        words: page.trouble.words ?? ""
                        links: (page.trouble.ways ?? []).map(each => ({ text: each.text, name: "fileTrouble_" + each.way, run: () => own.goOn(page.trouble, each.way) }))
                    }
                    // A save that found another program's there: the line over the file says so from then on.
                    Connections {
                        target: page.content
                        function onEditChanged() { if (page.content.otherOnDisk) looking.start() }
                    }
                    // While it is written to the device its steps wait.
                    Binding { target: page.content; property: "writing"; value: own.uploads(page.content) }
                    FileViewer {
                        id: viewer
                        objectName: "fileTabsViewer"
                        // Another one may have been chosen in the list meanwhile.
                        onActiveFocusChanged: if (activeFocus) own.agree()
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        content: page.content
                        editToolsShown: page.editable
                        undoOffered: panel.takesUndoKey
                        onUndoNoted: words => notice.say(words)
                        menuButtonShown: panel.toolsShown
                        downloadOffered: panel.toolsShown && !page.kept.is
                        changesOffered: !panel.toolsShown || page.editable
                        reloadAsks: false
                        saveFolder: panel.toolsShown ? panel.files.saveFolder : ""
                        ofDevice: !!page.facts.beside
                        waitingFor: { void own.tick; return reading ? panel.files.transfers.waitingFor(page.content.localFile) : "" }
                        low: own.low
                        deviceConnected: !!page.facts.here
                        reloadable: page.reloadable
                        readOnlyNote: own.readOnlyNote(page.content)
                        endpointsShown: own.points
                        onEndpointRequested: (path, place) => panel.endpointRequested(path, place)
                        programShown: own.programs
                        onProgramRequested: place => panel.programRequested(place)
                        onDownloadRequested: own.download()
                        writeOffered: page.editable && own.offers && !!page.content && page.content.devicePath.length > 0
                        writeBlocked: writeOffered && page.visible ? own.whyNot(page.content) : ""
                        onWriteRequested: own.write(page.content)
                        onReloadRequested: own.readAgain(page.index)
                        onMenuOpening: earlierOffered = panel.files.versionsOf(page.content.localFile).length > 0
                        onEarlierRequested: own.showEarlier(page.content.localFile)
                        onCopySaved: file => panel.files.saveFolder = String(panel.files.transfers.urlOfLocalFile(file)).replace(/\/[^\/]*$/, "")
                        onShowInFolderRequested: own.showInFolder()
                        onOpenExternallyRequested: place => own.openOutside(place)
                        onReadyChanged: {
                            if (!ready)
                                return
                            page.before = true
                            if (page.outside)
                                own.openOutside(page.content.localFile)
                            page.outside = false
                        }
                        // One that was open before is shown as it is here; a new one has nothing to show.
                        onCancelRequested: {
                            const place = page.content.localFile, path = page.content.devicePath
                            if (!page.before) {
                                own.close([place])
                                return
                            }
                            panel.files.transfers.cancelFor(place)
                            reopening.place = place
                            reopening.path = path
                            reopening.start()
                        }
                        onCloseRequested: own.close([page.content.localFile])
                    }
                }
            }
        }
    }

    // On the panel, not on the tab: a tab can go while its menu is open.
    Menu {
        id: menu
        objectName: "fileTabMenu"
        readonly property FileViewer viewer: panel.current
        readonly property bool away: !viewer || !viewer.reloadable
        readonly property string why: away ? qsTr(" (not connected)") : ""
        readonly property var content: viewer ? viewer.content : null
        // A file of this computer alone has nothing to do with the device.
        readonly property bool ofDevice: !!content && content.devicePath.length > 0
        // On its way to the device.
        readonly property bool busy: own.uploads(content)
        // What is shown is from before, and is no one's edit any more.
        readonly property bool older: !!content && !content.modified && !!own.facts[content.localFile]?.outside
        property bool kept: false
        onClosed: {
            own.toFront()
            if (earlierOver.place.length > 0)
                earlierOver.start()
        }
        onAboutToShow: {
            own.wake()
            kept = !!content && panel.files.versionsOf(content.localFile).length > 0
        }
        MenuItem { objectName: "fileTabMenuClose"; text: qsTr("&Close\tCtrl+W"); onTriggered: own.close(own.rows(row => row === own.at)) }
        MenuItem {
            objectName: "fileTabMenuCloseOthers"
            text: qsTr("Close &others") + (own.count > 1 ? "" : qsTr(" (only one tab)"))
            enabled: own.count > 1
            onTriggered: own.close(own.rows(row => row !== own.at))
        }
        MenuItem {
            objectName: "fileTabMenuCloseRight"
            text: qsTr("Close tabs to the righ&t") + (own.at < own.count - 1 ? "" : qsTr(" (none to the right)"))
            enabled: own.at < own.count - 1
            onTriggered: own.close(own.rows(row => row > own.at))
        }
        MenuItem { objectName: "fileTabMenuCloseAll"; text: qsTr("Close &all\tCtrl+Shift+W"); onTriggered: own.closeAll() }
        MenuSeparator {}
        MenuItem {
            objectName: "fileTabMenuReadAgain"
            visible: menu.ofDevice
            height: visible ? implicitHeight : 0
            text: qsTr("&Read again from the device%1\tCtrl+R").arg(menu.why)
            enabled: !menu.away && menu.viewer?.reading === false && !menu.busy
            onTriggered: own.readAgain(own.at)
        }
        MenuItem {
            objectName: "fileTabMenuProgram"
            // The button over the file is there only where it has room.
            visible: own.programs && !!menu.viewer && menu.viewer.ready && !!menu.content.decoded && menu.content.codecName === "Descriptor" // untranslated: a codec's name
            height: visible ? implicitHeight : 0
            text: qsTr("Your own &Qt program…")
            onTriggered: panel.programRequested(menu.content.localFile)
        }
        MenuItem {
            objectName: "fileTabMenuDownload"
            visible: panel.toolsShown
            height: visible ? implicitHeight : 0
            text: (menu.viewer && menu.viewer.edited ? qsTr("&Download…%1") : qsTr("&Download…%1\tCtrl+S")).arg(menu.why)
            enabled: !menu.away
            onTriggered: own.download()
        }
        MenuItem {
            objectName: "fileTabMenuSaveChanges"
            // The window's toolbar has it elsewhere.
            visible: panel.toolsShown && !!menu.content && menu.content.modified
            height: visible ? implicitHeight : 0
            enabled: !menu.busy
            text: qsTr("&Save the changes\tCtrl+S")
            onTriggered: own.save()
        }
        MenuItem {
            objectName: "fileTabMenuWrite"
            // Not from the device's own file; and of two the copy says that it is the one.
            visible: (own.writes || own.offers) && menu.ofDevice && !own.facts[menu.content.localFile]?.latest
            height: visible ? implicitHeight : 0
            enabled: !menu.busy && (own.writes ? panel.writeBlocked : visible ? own.whyNot(menu.content) : "").length === 0
            text: !!menu.content && own.paired(menu.content.localFile) ? qsTr("&Write your copy to the device…") : qsTr("&Write to the device…")
            onTriggered: own.writes ? panel.writeRequested() : own.write(menu.content)
        }
        MenuItem {
            objectName: "fileTabMenuRestore"
            visible: !!menu.viewer && menu.viewer.restorable
            height: visible ? implicitHeight : 0
            enabled: !menu.busy
            text: qsTr("R&estore the device's version…")
            onTriggered: menu.viewer.askRestore()
        }
        MenuItem {
            objectName: "fileTabMenuEarlier"
            visible: menu.kept
            height: visible ? implicitHeight : 0
            text: qsTr("Earlier versio&ns…")
            onTriggered: own.showEarlier(menu.content.localFile)
        }
        MenuItem {
            objectName: "fileTabMenuDiscard"
            visible: !!menu.content && menu.content.modified
            height: visible ? implicitHeight : 0
            enabled: !menu.busy
            text: qsTr("D&iscard the changes…")
            onTriggered: menu.viewer.askDiscard()
        }
        MenuItem {
            objectName: "fileTabMenuAsItIs"
            visible: menu.older
            height: visible ? implicitHeight : 0
            enabled: !menu.busy
            text: menu.content && own.facts[menu.content.localFile]?.downloaded ? qsTr("S&how the downloaded file") : qsTr("S&how it as it is now")
            onTriggered: own.showAsItIs(menu.content)
        }
        MenuItem {
            objectName: "fileTabMenuSave"
            visible: !!menu.viewer && (menu.viewer.changesOffered || menu.viewer.ownBytes)
            height: visible ? implicitHeight : 0
            text: panel.toolsShown ? qsTr("Sa&ve what is shown as…\tCtrl+Shift+S") : qsTr("Save a cop&y as…\tCtrl+Shift+S")
            enabled: !!menu.viewer && menu.viewer.ready
            onTriggered: own.saveShown()
        }
        MenuSeparator {}
        MenuItem { objectName: "fileTabMenuCopyPath"; text: qsTr("Copy &path\tAlt+Shift+C"); onTriggered: Clipboard.setText(menu.viewer.shownPath) }
        MenuItem { objectName: "fileTabMenuCopyLocal"; text: qsTr("Copy &local path"); onTriggered: Clipboard.setText(own.nativePlace()) }
        MenuItem { objectName: "fileTabMenuShow"; text: qsTr("Show in &folder\tAlt+Shift+R"); onTriggered: own.showInFolder() }
        MenuItem {
            objectName: "fileTabMenuOutside"
            text: qsTr("Open in another pro&gram")
            enabled: !!menu.viewer && menu.viewer.ready
            onTriggered: own.openOutside(menu.viewer.content.localFile)
        }
    }
    FilesEarlier {
        id: earlier
        files: panel.files
        onChosen: place => own.openEarlier(place)
        onFolderAsked: place => own.openOutside(place.replace(/\/[^\/]*$/, ""))
        onClosed: own.toFront()
    }
    UnsavedChangesDialog { id: unsaved; objectName: "fileTabsUnsaved" }
    FilesDownload {
        id: ask
        files: panel.files
        onRefused: (words, link, again) => notice.say(words, link, again, { failed: !again })
    }
    FilesQuestion {
        files: panel.files
        asks: own.asks
        onClosed: if (own.asks) own.toFront()
        onRefused: words => own.refused(words)
    }
}
