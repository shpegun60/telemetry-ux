// What is to be said of the downloads, and of what is written to the device, in one line: the one that runs, else the last that
// failed, else the last that went well. What is read to be opened is not one of them. MIT.
import QtQml
import Telemetry

QtObject {
    id: now
    property TelemetryFiles files: null
    property int row: -1
    property bool runs: false
    property bool failed: false
    property bool saved: false
    // It goes to the device; and its id, for another try.
    property bool up: false
    property string id: ""
    property string name: ""
    property string reason: ""
    // How many more run or wait; how far it is, -1 while that is not known.
    property int more: 0
    property int percent: -1

    onFilesChanged: look()
    readonly property Connections heard: Connections {
        target: now.files ? now.files.transfers : null
        function onDataChanged() { now.look() }
        function onRowsInserted() { now.look() }
        function onRowsRemoved() { now.look() }
        function onModelReset() { now.look() }
        function onSummaryChanged() { now.look() }
    }
    function look() {
        const model = files ? files.transfers : null
        // DeviceFileTransfers' roles and states, as numbers.
        const get = (at, role) => model.data(model.index(at, 0), Qt.UserRole + role)
        let running = -1, waiting = -1, broken = -1, done = -1, active = 0
        for (let at = 0; model && at < model.rowCount(); ++at) {
            if (get(at, 11))
                continue
            const state = get(at, 4)
            if (get(at, 10)) {
                ++active
                if (state !== 0 && running < 0)
                    running = at
                else if (state === 0 && waiting < 0)
                    waiting = at
            } else if (state === 4) {
                broken = at
            } else if (state === 2 || state === 6) {
                done = at
            }
        }
        const found = running >= 0 ? running : waiting >= 0 ? waiting : broken >= 0 ? broken : done
        name = found < 0 ? "" : get(found, 1)
        up = found >= 0 && get(found, 12) === true
        id = found < 0 ? "" : model.idAt(found)
        const progress = active > 0 ? get(found, 7) : -1
        percent = progress < 0 ? -1 : Math.round(progress * 100)
        more = Math.max(0, active - 1)
        reason = found >= 0 && active === 0 && broken >= 0 ? get(found, 9) : ""
        row = found
        runs = active > 0
        failed = active === 0 && broken >= 0
        saved = active === 0 && broken < 0 && done >= 0
    }
}
