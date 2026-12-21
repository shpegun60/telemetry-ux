// The Batch's "+ Add a Field, Command or Service" (BA-1, WL-10b):
// PathAddRow with the Batch's mask and words. It lists every kind - groups,
// Fields (and a Field's members and elements, each a read of the Field),
// Commands, Services; a kind word first ("command ", "service ") lists that
// kind only. Enter adds the next item: a Field read (a write-only one
// written), a Command run, a Service called, at its initial values or at
// those typed after it in its own form ("control/Scale value=2 factor=3",
// missing ones at zero); "path = value" writes a Field. A group brings every
// Field, Command and Service under it, all enabled (DD-2); with changes off
// its reads come and what acts is left out, in words with "Allow changes".
// Several pasted lines are added at once, or none. Presentation only: the
// BatchList resolves and adds. MIT.
import QtQuick

PathAddRow {
    id: batchAdd
    objectName: "batchAddRow"
    namePrefix: "batchAdd"
    target: PathCompletion.Batch
    checker: batch
    // Whether changes are allowed, and what moved, are the Batch's: a PanelFacet.
    facet: batch
    // The Batch it adds to, a BatchList; it defaults from `provider`, which
    // also lists the paths typed (a PathCompletionSource) and may be left
    // out, as the host's own Batch lists none.
    property BatchList batch: provider && provider.batch ? provider.batch : null
    // The last notice was a refusal, said in the error colour.
    property bool lastRefused: false
    // The last addition's Commands and Services (their uids), for "Keep only
    // the reads", and whether it held reads too.
    property var lastCalls: []
    property bool lastMixed: false
    // Changes off left something out: "Allow changes" on the notice.
    property bool lastAllow: false
    readonly property bool usable: !!batch && batch.supported
    restText: !batch || !batch.connected ? qsTr("Connect to a device to add to the Batch")
            : usable ? qsTr("Add a Field, Command or Service") : qsTr("This device has no Batch")
    placeholderText: qsTr("Name or path, such as Counter or control/Scale value=2")
    accessibleName: qsTr("Add to the Batch")
    accessibleDescription: qsTr("Type a name or a path. Tab completes a segment; Enter adds the highlighted one, or everything in a group. Values follow a Command's path as name=value; path = value writes a Field.")
    enabled: usable && !batch.pending
    // Just before an addition: the panel notes where new rows begin, so they settle in (DD-1).
    signal adding()
    adapter: QtObject {
        function add(lines) {
            batchAdd.adding()
            const result = batchAdd.batch.addPaths(lines)
            if (!result)
                return null
            const added = result.added || 0
            const ok = result.status === "ok" && added > 0
            batchAdd.lastRefused = !ok && (result.message || "").length > 0
            batchAdd.lastCalls = ok && result.calls && result.calls.length > 0 ? Array.from(result.calls) : []
            batchAdd.lastMixed = ok && batchAdd.lastCalls.length > 0 && (result.reads || 0) + (result.writes || 0) > 0
            batchAdd.lastAllow = result.allow === true
            // One step to undo (UR-1); serial is the step's.
            return { notice: result.message || "", undoable: ok, serial: ok ? result.serial || 0 : 0, clear: ok,
                     refused: batchAdd.lastRefused, calls: batchAdd.lastCalls, allow: batchAdd.lastAllow }
        }
    }
}
