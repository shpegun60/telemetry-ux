// The Watchlist's "+ Add a path" (WL-4b, WL-10b): PathAddRow with the
// Watchlist's mask and words. It lists what holds a value - groups, Fields,
// a Field's members and elements; Enter on a group adds every value under
// it, on a struct all its values. A path the device lacks is kept as a row
// (WL-4c), and so is one typed with no device (WL-8); one already watched
// shows its row. A Command, a Service or a write-only Field typed is
// refused in words. Several pasted lines are added at once, "path = value"
// lines copied from the Watchlist included. Presentation only: the provider
// resolves and adds. MIT.
//
// It takes the Watchlist's source as a typed facet: `watch` (a WatchValues),
// which by default is the `watch` of the `provider` (a PanelProvider), and
// which the host may set instead with no provider at all. The row completes
// what is typed from the facet (a facet that lists nothing gives a row that
// still checks and adds what is typed) and says "Allow changes" through it.
import QtQuick

PathAddRow {
    id: watchAdd
    objectName: "watchAddRow"
    namePrefix: "watchAdd"
    target: PathCompletion.Watchlist
    property WatchValues watch: provider && provider.watch ? provider.watch : null
    completionSource: watch
    facet: watch
    // Enter on a value already watched: show its row (a source row).
    signal reveal(int row, string notice)
    restText: qsTr("Add a path")
    placeholderText: qsTr("device/Config.Gain, data/Samples[3]")
    accessibleName: qsTr("Add a path to the Watchlist")
    accessibleDescription: qsTr("Type or paste paths, one per line. Tab completes a segment; Enter adds; a group adds every value under it.")
    adapter: QtObject {
        function reveal(check) {
            watchAdd.reveal(check.row, check.words || check.message || "")
            watchAdd.clear()
        }
        function add(lines) {
            const result = watchAdd.watch ? watchAdd.watch.addPaths(lines) : null
            if (!result)
                return null
            const added = result.added || 0
            const kept = result.missing ? result.missing.length : 0
            const parts = []
            const first = lines[0].split(" = ")[0].split("\t")[0].trim()
            // Typed with no device (WL-8): kept as rows read on a device that has them.
            const offline = result.offline === true
            if (offline && kept === 1 && lines.length === 1)
                parts.push(qsTr("Added %1; it is read on a device that has it").arg(first))
            else if (offline && kept > 0)
                parts.push(qsTr("Added %L1; each is read on a device that has it").arg(kept))
            else if (lines.length === 1 && kept === 1)
                parts.push(qsTr("Added %1, not on this device").arg(first))
            else if (added > 0)
                parts.push(lines.length === 1 && added === 1 && !result.from ? qsTr("Added %1").arg(first)
                           : lines.length === 1 && result.from ? qsTr("Added %L1 values from %2").arg(added).arg(result.from)
                           : lines.length === 1 ? qsTr("Added %L1 values of %2").arg(added).arg(first)
                           : qsTr("Added %L1").arg(added))
            if (result.already > 0)
                parts.push(qsTr("%L1 already watched").arg(result.already))
            if (kept > 0 && lines.length > 1 && !offline)
                parts.push(qsTr("%L1 not on this device").arg(kept))
            if (result.refused && result.refused.length > 0)
                parts.push(result.refused.length === 1 ? result.refused[0].reason
                                                       : qsTr("%L1 refused").arg(result.refused.length))
            if (result.status === "capacity" && result.message)
                parts.push(result.message)
            if (result.status !== "ok" && result.status !== "capacity")
                parts.push(result.message || qsTr("Not added: %1").arg(result.status))
            return {
                notice: parts.join(" · "),
                undoable: added > 0 || kept > 0,
                serial: typeof result.serial === "number" ? result.serial : 0,
                clear: added > 0 || kept > 0 || (result.already > 0 && parts.length === 1),
                refused: !(added > 0 || kept > 0) && result.status !== "ok"
            }
        }
    }
}
