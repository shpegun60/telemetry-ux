// Which session's bar keeps its way to the device under each name of the program's
// settings (TelemetryConnectionBar): two sessions under one name would each open the
// other's device next time. Not a type of the module. MIT.
.pragma library

const bars = {}

// Takes a name for a session's bar; true when another session's has it already.
function take(name, session) {
    const others = bars[name] ?? (bars[name] = [])
    const shared = others.some(each => each !== session)
    others.push(session)
    return shared
}

function leave(name, session) {
    const others = bars[name] ?? []
    const at = others.indexOf(session)
    if (at >= 0)
        others.splice(at, 1)
}
