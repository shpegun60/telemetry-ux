// What the bars of a program (TelemetryConnectionBar) have to know of each other. Not a
// type of the module. MIT.
.pragma library

// Which session's bar keeps its way to the device under each name of the program's
// settings: two sessions under one name would each open the other's device next time.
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

// The links whose port a person has chosen or cleared ("" here), and those with one that a
// bar has only offered. The bar on the next page has to know it, too.
const ports = []

function note(link, offered) {
    const others = ports.filter(each => each.link !== link && each.link?.label !== undefined)
    ports.splice(0, ports.length, ...others, { link: link, offered: offered })
}

// undefined: neither.
function noted(link) {
    return ports.find(each => each.link === link)?.offered
}
