// Where the device is, the button that connects, how the connection stands and why
// there is none: ready for the top of a window, whatever its width. MIT.
//
//   TelemetryConnectionBar { session: dev; Layout.fillWidth: true; links: [SerialLink {}] }
//
// - The network alone, or the links beside it: a SerialLink of Telemetry.Serial gives
//   the computer's ports by what they are, and one typed. The only port on USB is put
//   into the empty field, once: it is likely the device. Connecting stays the person's.
// - The reason stays said while reconnectInterval tries again, and what the program
//   names and this device does not have (TelemetrySession.missing) stands under
//   "Connected".
// - A device with another firmware than a program with types was built for is refused: what
//   changed in it stands under the bar, and Save (TelemetryRefusal).
// - The address has a list of the last eight devices there were, by their names, with where and when; a row
//   fills the fields and connects nothing. "192.168.1.10:5577", typed or pasted, fills both.
// - The ports say which device was there last, "Pump 3 was here, 14:20": never that it is, for nobody knows
//   that before a connection, and nothing where the last one did not say who it is, or was refused before it did.
// - How much of a slow device's description has come is said after a second.
// - What a person chose last is there at the next start, from the program's own
//   settings (QCoreApplication::setOrganizationName and setApplicationName give them
//   their place), and wins over the address the program begins with; with autoConnect
//   it is where the session connects. Nothing is kept where `category` is "".
// - What the program puts inside it stands after the state, at the right:
//
//   TelemetryConnectionBar { session: dev; Button { text: "Settings"; onClicked: ... } }
//
// May still change.
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
import "ConnectionMemory.js" as Memory
import "FilesPanels.js" as Panels

ThemedPane {
    id: bar
    property TelemetrySession session: null
    // The ways beside the network, in the order they are offered. None: the network, or
    // the link the session has by itself, which is then only named.
    property list<TelemetryLink> links
    // Whether the network is one of the ways where there are links. Off: a device that has only a serial port.
    property bool network: true
    // The name of its place in the program's settings: a bar for a second device gives
    // one of its own. "": the choice is not kept.
    property string category: "Connection"
    default property alias content: extras.data

    padding: 0
    background: null
    font.pointSize: Type.body
    implicitWidth: own.needed

    Component.onCompleted: own.begin(true)
    Component.onDestruction: own.end()
    onSessionChanged: own.again()
    onCategoryChanged: own.again()
    onLinksChanged: own.offer()
    onNetworkChanged: own.again()

    QtObject {
        id: own
        property bool begun: false
        // A link's field is being typed in: it is not written over.
        property bool typing: false
        // The links there are to choose from. One that is null now keeps its place: the program
        // may name the session's own, `links: [dev.link]`, and that is null while the network
        // is chosen.
        property var places: []
        property var ways: []
        // 0 is the network, then the links in their order. nearest: the first of them that is offered.
        property int way: 0
        readonly property int nearest: bar.network || ways.length === 0 ? 0 : 1
        readonly property TelemetryLink link: way > 0 && way <= ways.length ? ways[way - 1] : null
        // Destroyed under the bar: it is offered no more.
        onLinkChanged: if (begun && way > 0 && !link) offer()
        // The session's own, where the program offers none: named here, not chosen.
        readonly property TelemetryLink given: ways.length === 0 && bar.session ? bar.session.link : null
        // A link with a port and a baud rate, as SerialLink has; another is only named.
        readonly property bool serial: !!link && link.portName !== undefined && link.baudRate !== undefined
        readonly property var ports: serial ? link.ports ?? [] : []
        // A driver may be slow to say which ports there are. A link that does not say so knows them.
        readonly property bool portsKnown: !serial || link.portsKnown !== false
        readonly property bool connected: !!bar.session && bar.session.connected
        // It says its name a moment after it is there: ConnectionSession.IdentityState.Reading.
        readonly property bool naming: connected && bar.session.connection.identityState === 1
        // Files and no values: a connection too, and it is ended the same way.
        readonly property bool held: connected || (!!bar.session && (bar.session.trying || bar.session.connection.filesOnly))
        readonly property bool refused: !!bar.session && bar.session.refused
        readonly property string problem: bar.session ? bar.session.problem : ""
        readonly property var missing: connected ? bar.session.missing : []
        // The devices there were, the newest first: [{ host, port, id, name, keeps, at }], and those at the serial
        // ports: [{ place, id, name, keeps, at }]. today: when their list was opened last, for the words of when.
        property var devices: []
        property var guests: []
        // The one that is there, as it was written down last: when it goes is when it was there.
        property var guest: null
        property date today: new Date()
        // One that has said its name, or that it has none; also one that serves its files alone.
        readonly property bool known: !!bar.session && (connected || bar.session.connection.filesOnly) && bar.session.connection.identityState !== 1
        // A refused one was there last, and nobody knows who it was.
        onRefusedChanged: if (refused && settings) {
            const port = standsAt("serial")
            guests = lastOnes("ports").filter(each => port.length === 0 || !same(each.place, port))
            settings.setValue("ports", JSON.stringify(guests))
        }
        onKnownChanged: {
            if (known)
                remember()
            else
                left()
        }
        // How much of its description has come, once that has taken a second; -1 while nothing is said.
        property bool slow: false
        readonly property int percent: slow && !!bar.session && bar.session.connecting && bar.session.connection.descriptorTotal > 0
            ? Math.floor(100 * bar.session.connection.descriptorReceived / bar.session.connection.descriptorTotal) : -1
        property var settings: null
        property string name: ""
        property TelemetrySession keeper: null
        // The way to the device as the program itself says it. What a person chose is kept together with it, and
        // is for a program that still says the same: one that names another address now, or a new program of an
        // old name, begins at its own.
        property string written: ""
        property TelemetrySession writer: null

        // What a serial line lost and the session has asked for again (SDK 1.7.0): the value came, a little later, and
        // nothing else says so. Several in a minute are a cable that is too long, or a rate too high for it.
        readonly property string lostWords: {
            const connection = bar.session?.connection ?? null, lost = connected ? connection.lostAnswers ?? 0 : 0
            if (lost === 0)
                return ""
            const last = connection.lastLostAnswer.toLocaleTimeString(Qt.locale(), "HH:mm")
            return lost === 1 ? qsTr("1 answer was lost on the line and asked for again, at %1").arg(last)
                              : qsTr("%L1 answers were lost on the line and asked for again, the last at %2").arg(lost).arg(last)
        }

        // Widths, so that every word fits: all on one line, or the way to the device over
        // the button and the state, or the fields under the way too, or the program's own
        // controls on a line of theirs.
        readonly property real gap: Type.groupSpacing
        readonly property real room: Math.floor(bar.availableWidth)
        // An address whole, beside the arrow of its list.
        readonly property real least: Math.round(Math.max(Type.bodyPixels * 8.5, address.visible && address.listOffered
            ? metrics.advanceWidth("255.255.255.255") + address.leftPadding + address.rightPadding + 2 : 0))
        // The state's own words, a long name of a device only so far; then it is cut and hovered.
        readonly property real stateLeast: Math.round(Math.max(Type.bodyPixels * 12,
            Math.min(Type.bodyPixels * 24, metrics.advanceWidth(standing.words) + 2)))
        readonly property real extra: extras.implicitWidth > 0 ? Math.ceil(extras.implicitWidth) + gap : 0
        readonly property real beside: serial ? baud.width + gap : link || given ? 0 : port.width + gap
        readonly property real wayWidth: wayBox.visible ? Math.ceil(wayBox.implicitWidth) + gap : 0
        readonly property real fields: wayWidth + least + beside
        readonly property real tail: button.width + gap + stateLeast + extra
        readonly property real needed: fields + gap + tail
        // Which one is looked for, and where, is said whole: what such words take more has a line of its own sooner. The bar
        // itself does not ask for more room for that, or a window would grow as a device goes.
        readonly property real more: !!bar.session && bar.session.lookingFor.length > 0
            ? Math.max(0, Math.ceil(metrics.advanceWidth(standing.words)) + 2 - stateLeast) : 0
        readonly property bool oneLine: needed + more <= room
        readonly property bool wayAlone: wayBox.visible && fields > room
        readonly property bool extrasAlone: extra > 0 && tail > room
        readonly property real where: Math.max(0, oneLine ? Math.min(Math.round(Type.bodyPixels * 16), least + room - needed - more)
            : room - beside - (wayAlone ? 0 : wayWidth))
        readonly property real rest: room - button.width - gap - (extrasAlone ? 0 : extra)
        // In a narrow window the state has a line of its own, or two or three, once it does not fit beside the button.
        readonly property bool stateAlone: !oneLine && metrics.advanceWidth(standing.words) + 2 > rest
        readonly property real said: Math.max(0, oneLine ? room - wayWidth - where - beside - gap - button.width - gap - extra
            : stateAlone ? room : rest)

        function offer() {
            // A link always has a label; one that is destroyed has nothing.
            const alive = link => !!link && link.label !== undefined
            places = Array.from(bar.links, (link, at) => alive(link) ? link : alive(places[at]) ? places[at] : null)
            const now = places.filter(alive)
            if (now.length === ways.length && now.every((link, at) => link === ways[at]))
                return
            // The one that was chosen is taken from the list: the session has it from here.
            const gone = !!keeper && !!keeper.link && ways.indexOf(keeper.link) >= 0 && now.indexOf(keeper.link) < 0
            ways = now
            if (gone)
                keeper.link = null
            again()
        }
        function begin(first) {
            begun = true
            claim(first)
        }
        function end() {
            left()
            begun = false
            if (keeper && name.length > 0)
                Memory.leave(name, keeper)
        }
        // Another session, another name, other links: as if made anew.
        function again() {
            if (!begun)
                return
            end()
            begin(false)
        }
        function claim(first) {
            if (settings)
                settings.destroy()
            settings = null
            name = bar.category
            keeper = bar.session
            if (!keeper)
                return
            way = Math.max(nearest, keeper.link ? ways.indexOf(keeper.link) + 1 : 0)
            if (first || writer !== keeper) {
                writer = keeper
                written = JSON.stringify([way, keeper.host, keeper.port].concat(ways.map(link => [onlyOffered(link) ? "" : link.portName ?? "", link.baudRate ?? 0])))
            }
            if (name.length > 0) {
                if (Memory.take(name, keeper))
                    console.warn("Two TelemetryConnectionBars of two sessions keep their way to the device under one name, \""
                                 + name + "\": each will open the other's. Give one of them a category of its own.")
                if (Application.organization.length === 0 && Application.domain.length === 0)
                    console.warn("TelemetryConnectionBar keeps no address: the program has no name for its settings. "
                                 + "Call QGuiApplication::setOrganizationName() before the window is made, or say category: \"\".")
                else
                    settings = kept.createObject(bar, { category: name })
            }
            devices = lastOnes("devices")
            guests = lastOnes("ports")
            remember()
            const before = target()
            // It has its device, or looks for the one the program named: what was kept is for another time.
            if (!held || first && keeper.autoConnect && !keeper.connected)
                recall()
            else
                recallLinks(keeper.link)
            show()
            // The session began before there was a bar to say where, or could not: no port was named.
            if (first && keeper.autoConnect && !keeper.connected && target() !== before) {
                keeper.close()
                Qt.callLater(connect)
            }
            // Not before the program has its say about the port, and so that nothing connects by it.
            Qt.callLater(offerPort)
        }
        function target() {
            const link = keeper.link
            return link ? link.label : keeper.host + ":" + keeper.port
        }
        function recall() {
            const stored = (key, otherwise) => settings ? settings.value(key, otherwise) : otherwise
            // Kept by a library before 1.8.0, it does not say for which program.
            if (String(stored("program", written)) !== written)
                return choose()
            const last = Number(stored("way", way))
            way = last >= nearest && last <= ways.length ? last : way
            keeper.host = String(stored("host", keeper.host))
            keeper.port = Number(stored("port", keeper.port))
            recallLinks(null)
            choose()
        }
        // What was chosen of the links, but for one that the session is on: its port is the connection's.
        function recallLinks(besides) {
            const stored = (key, otherwise) => settings ? settings.value(key, otherwise) : otherwise
            if (String(stored("program", written)) !== written)
                return
            for (let at = 0; at < ways.length; ++at) {
                const link = ways[at]
                if (link.portName === undefined || link.baudRate === undefined || link === besides)
                    continue
                const was = stored("serialPort" + (at + 1), null) ?? null
                if (was !== null) {
                    settle(link)
                    link.portName = String(was)
                }
                link.baudRate = Number(stored("baudRate" + (at + 1), link.baudRate))
            }
        }
        // The way is the session's next open().
        function choose() {
            if (ways.length > 0 && keeper)
                keeper.link = link
        }
        // What the session and the link have, in the fields; not over what is being typed.
        function show() {
            if (!keeper)
                return
            if (address.text !== keeper.host)
                address.text = keeper.host
            address.lastLength = address.text.length
            if (Number(port.text) !== keeper.port)
                port.text = keeper.port
            if (!serial || !link)
                return
            if (serialPort.text !== link.portName)
                serialPort.text = link.portName
            if (Number(baud.text) !== link.baudRate)
                baud.text = link.baudRate
        }
        // "192.168.1.10:5577" and "[fe80::1]:5577" are an address and a port; an address with more colons and no
        // brackets is one by itself. null: it is not both.
        function both(text) {
            const parts = /^\[([^\]]+)\]:(\d{1,5})$/.exec(text.trim()) ?? /^([^:]+):(\d{1,5})$/.exec(text.trim())
            const number = parts ? Number(parts[2]) : 0
            return number > 0 && number <= 65535 ? { host: parts[1], port: number } : null
        }
        function joined(host, port) {
            return host.indexOf(":") >= 0 ? "[" + host + "]:" + port : host + ":" + port
        }
        // Both fields from one text; false for a text that is not both.
        function split(text) {
            const place = both(text)
            if (!place || !keeper)
                return false
            keeper.host = place.host
            keeper.port = place.port
            show()
            return true
        }
        function lastOnes(key) {
            try {
                const all = JSON.parse(String((settings ? settings.value(key, "[]") : "[]") ?? "[]"))
                const fits = each => !!each && (key === "ports" ? typeof each.place === "string" && typeof each.id === "string" && each.id.length > 0
                                                                : typeof each.host === "string" && each.port > 0)
                return Array.isArray(all) ? all.filter(fits) : []
            } catch (error) {
                return []
            }
        }
        // The device that is there now goes first: one row for an address or a port, whoever was there before, and
        // one for a device that says which one it is, wherever it was.
        function remember() {
            if (!known || !settings)
                return
            const connection = bar.session.connection, port = standsAt("serial")
            const now = { id: connection.deviceId, name: bar.session.deviceName, keeps: connection.keepsName, at: Date.now() }
            const place = /^(.+):(\d+)$/.exec(standsAt("tcp"))
            if (port.length > 0)
                guest = Object.assign({ place: port }, now)
            else if (place)
                guest = Object.assign({ host: place[1], port: Number(place[2]) }, now)
            else
                return
            note()
        }
        // Where the connection that there is, or was last, leads, "COM6" of "serial:COM6": the session's link, and its
        // address, are those of the next one. "" when it is of another kind.
        function standsAt(kind) {
            const target = bar.session.connection.target()
            return target.startsWith(kind + ":") ? target.slice(kind.length + 1) : ""
        }
        // It went, just now.
        function left() {
            if (!guest)
                return
            today = new Date()
            guest = Object.assign({}, guest, { at: Date.now() })
            note()
            guest = null
        }
        function note() {
            if (!settings)
                return
            const now = guest, serial = now.place !== undefined, key = serial ? "ports" : "devices"
            const others = lastOnes(key).filter(each => !(serial ? same(each.place, now.place) : each.host === now.host && each.port === now.port)
                                                        && !(now.id.length > 0 && each.id === now.id))
            // Of a port nothing stands there for one that does not say who it is: it is not the one before it either.
            const all = (serial && now.id.length === 0 ? [] : [now]).concat(others).slice(0, serial ? 16 : 8)
            if (serial)
                guests = all
            else
                devices = all
            settings.setValue(key, JSON.stringify(all))
        }
        // "Pump 3 was here, 14:20": by port, as each is called now, and its name alone, which may be shortened; the sign
        // beside it, the first digits of its ID, may not.
        function guestAt(port, called) {
            const at = guests.findIndex(each => same(each.place, port))
            if (at < 0 || !called[at])
                return { note: "", noteName: "" }
            const name = called[at], space = name.lastIndexOf(" "), sign = name.slice(space + 1).split("…")[0] // untranslated: as shortId() has it
            return { note: Panels.fill(qsTr("%1 was here, %2"), name, when(guests[at].at)),
                     noteName: space > 0 && sign.length > 0 && guests[at].id.startsWith(sign) ? name.slice(0, space) : name }
        }
        // "12:04", "yesterday", "24/12/2026".
        function when(at) {
            const day = new Date(at), before = new Date(today.getFullYear(), today.getMonth(), today.getDate() - 1)
            return day.toDateString() === today.toDateString() ? day.toLocaleTimeString(Qt.locale(), "HH:mm")
                 : day.toDateString() === before.toDateString() ? qsTr("yesterday") : day.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
        }
        // Whether two texts name one port: /dev/ttyACM0 is ttyACM0, and Windows takes com6 for COM6.
        function same(one, other) {
            const plain = name => {
                const last = name.replace(/^\/dev\//, "")
                return Qt.platform.os === "windows" ? last.toUpperCase() : last
            }
            return plain(one) === plain(other)
        }
        // Whether the computer has that port, as far as its list can say: a path like
        // /dev/serial/by-id/... is another name of one.
        function listed(name) {
            return name.replace(/^\/dev\//, "").indexOf("/") >= 0 || ports.some(port => same(port, name))
        }
        function look() {
            if (link.lookForPorts !== undefined)
                link.lookForPorts()
            else
                link.refreshPorts()
        }
        // Somebody has chosen or cleared the link's port, now or at an earlier start: none is
        // offered there.
        function settle(link) {
            Memory.note(link, "")
        }
        // A port that nobody has typed, picked or connected with yet. It is not kept, or
        // autoConnect would open next time what stands at that port then.
        function onlyOffered(link) {
            const offered = Memory.noted(link) ?? ""
            return offered.length > 0 && link.portName === offered
        }
        // A person's choice, typed or taken from the list; "" is one too.
        function choosePort(name) {
            settle(link)
            type("portName", name)
        }
        function offerPort() {
            const likely = serial ? link.likelyPort ?? "" : ""
            if (!begun || held || likely.length === 0 || link.portName.length > 0 || Memory.noted(link) !== undefined)
                return
            Memory.note(link, likely)
            link.portName = likely
        }
        function type(property, value) {
            typing = true
            link[property] = value
            typing = false
        }
        function keep() {
            if (!settings || !keeper)
                return
            settings.setValue("program", written)
            settings.setValue("way", way)
            settings.setValue("host", keeper.host)
            settings.setValue("port", keeper.port)
            if (!serial)
                return
            // One that nobody has chosen yet is not kept as one that was cleared, and what is
            // there from a program that began elsewhere is not this one's.
            const key = "serialPort" + way
            if (Memory.noted(link) === "" || link.portName.length > 0 && !onlyOffered(link))
                settings.setValue(key, link.portName)
            else if ((settings.value(key, null) ?? null) !== null)
                settings.setValue(key, null)
            settings.setValue("baudRate" + way, link.baudRate)
        }
        // A person connects, not autoConnect: that is a choice of the port that stands there. And
        // a field that was emptied says again what is used.
        function press() {
            if (keeper && serial && link.portName.length > 0)
                settle(link)
            if (address.visible)
                split(address.text)
            show()
            connect()
        }
        function connect() {
            if (!keeper || held)
                return
            choose()
            keep()
            // The fields are shut while there is a connection: the keys go on from the button.
            if (bar.activeFocus)
                button.forceActiveFocus(Qt.OtherFocusReason)
            keeper.open()
        }
        // "a", "a and b", "a, b, c and 4 more".
        function names(all) {
            const shown = all.length > 4 ? all.slice(0, 3) : all.slice()
            const last = all.length > 4 ? qsTr("%L1 more").arg(all.length - 3) : shown.length > 1 ? shown.pop() : ""
            return last.length > 0 ? qsTr("%1 and %2").arg(shown.join(", ")).arg(last) : shown[0]
        }
    }
    Component { id: kept; Settings {} }
    Connections {
        target: bar.session
        function onAddressChanged() { own.show() }
        // Renamed while it is there.
        function onDeviceChanged() { own.remember() }
        function onLinkChanged() {
            // The program chose one of them itself.
            const at = bar.session.link ? own.ways.indexOf(bar.session.link) : -1
            if (own.begun && own.ways.length > 0 && (at >= 0 || !bar.session.link)) {
                own.way = Math.max(own.nearest, at + 1)
                own.show()
                Qt.callLater(own.offerPort)
            }
        }
    }
    Connections {
        target: own.serial ? own.link : null
        function onChanged() { if (!own.typing) own.show() }
        function onPortsChanged() { Qt.callLater(own.offerPort) }
    }
    // A device plugged in, or out, while its port is being chosen.
    Timer {
        interval: 2000
        repeat: true
        triggeredOnStart: true
        running: own.serial && !own.held && bar.visible
        onTriggered: own.look()
    }
    Timer {
        interval: 1000
        running: !!bar.session && bar.session.connecting
        onRunningChanged: if (running) own.slow = false
        onTriggered: own.slow = true
    }
    FontMetrics { id: metrics; font: bar.font }

    contentItem: Flow {
        spacing: own.gap

        ComboBox {
            id: wayBox
            objectName: "connectionWay"
            visible: own.ways.length > own.nearest
            enabled: !own.held
            implicitContentWidthPolicy: ComboBox.WidestText
            width: own.wayAlone ? own.room : implicitWidth
            model: (own.nearest === 0 ? [qsTr("Network")] : []).concat(own.ways.map(link => link.portName !== undefined ? qsTr("Serial port") : link.label))
            currentIndex: own.way - own.nearest
            // With another list the box goes to its first row by itself.
            onModelChanged: currentIndex = Qt.binding(() => own.way - own.nearest)
            onActivated: index => {
                own.way = index + own.nearest
                own.choose()
                own.show()
                own.keep()
                Qt.callLater(own.offerPort)
            }
            Accessible.name: qsTr("Way to the device")
        }
        ChoiceField {
            id: address
            objectName: "connectionAddress"
            // A paste is split at once, what is typed when the field is left: the port's digits come one by one.
            property int lastLength: 0
            visible: !own.link && !own.given
            enabled: !own.held
            width: own.where
            listWidth: Math.max(width, Math.min(bar.width, Math.round(Type.bodyPixels * 28)))
            placeholderText: qsTr("Address")
            listName: qsTr("Last devices")
            same: (one, other) => one === other || one === own.joined(other, Number(port.text))
            choices: {
                void own.today // another name may have been given since
                const called = bar.session ? bar.session.calledAll(own.devices) : []
                return own.devices.map((each, at) => {
                    const where = own.joined(each.host, each.port), name = called[at] ?? ""
                    return { value: where, title: name || where, detail: name ? qsTr("%1, %2").arg(where).arg(own.when(each.at)) : own.when(each.at) }
                })
            }
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onListOpening: {
                own.today = new Date()
                own.devices = own.lastOnes("devices")
            }
            onTextEdited: {
                const pasted = text.length - lastLength > 1
                lastLength = text.length
                if (bar.session && !(pasted && own.split(text)))
                    bar.session.host = text
            }
            onPicked: value => {
                own.split(value)
                own.keep()
            }
            onEditingFinished: {
                own.split(text)
                own.keep()
            }
            onAccepted: own.press()
            Accessible.name: qsTr("Address of the device")
        }
        TextField {
            id: port
            objectName: "connectionPort"
            visible: address.visible
            enabled: !own.held
            width: Math.ceil(Math.max(metrics.advanceWidth("00000"), metrics.advanceWidth(placeholderText))) + leftPadding + rightPadding + 4
            placeholderText: qsTr("Port")
            validator: IntValidator { bottom: 1; top: 65535 }
            inputMethodHints: Qt.ImhDigitsOnly
            onTextEdited: if (bar.session) bar.session.port = Number(text)
            onEditingFinished: own.keep()
            onAccepted: own.press()
            Accessible.name: qsTr("Port of the device")
        }
        ChoiceField {
            id: serialPort
            objectName: "connectionSerialPort"
            readonly property var chosen: choices.find(choice => own.same(choice.value, text))
            // What it is, and who was there last.
            readonly property string words: chosen ? [chosen.detail, chosen.note].filter(each => each.length > 0).join("\n") : ""
            visible: own.serial
            enabled: !own.held
            width: own.where
            // Room for what each port is and who was there, whatever the field's own width.
            listWidth: Math.max(width, Math.min(bar.width, Math.round(Type.bodyPixels * 32)))
            placeholderText: qsTr("Choose a port")
            listName: qsTr("Ports on this computer")
            noChoices: own.portsKnown ? qsTr("No serial port on this computer") : qsTr("Looking for ports…")
            same: own.same
            choices: {
                void own.today
                const called = bar.session ? bar.session.calledAll(own.guests) : []
                return Array.from(own.ports, (name, at) => Object.assign({ value: name, detail: (own.link?.portDescriptions ?? [])[at] ?? "" }, own.guestAt(name, called)))
            }
            // "14:20" is of today: the day may be another one since that was written.
            onActiveFocusChanged: if (activeFocus) own.today = new Date()
            inputMethodHints: Qt.ImhNoPredictiveText
            onListOpening: {
                own.today = new Date()
                own.guests = own.lastOnes("ports")
                own.look()
            }
            onTextEdited: own.choosePort(text)
            onPicked: value => {
                own.choosePort(value)
                own.keep()
            }
            onEditingFinished: own.keep()
            onAccepted: own.press()
            Accessible.name: qsTr("Serial port")
            Accessible.description: words
            HoverHandler { id: overPort; onHoveredChanged: if (hovered) own.today = new Date() }
            ToolTip.visible: overPort.hovered && words.length > 0 && !listOpen
            ToolTip.text: words
        }
        ChoiceField {
            id: baud
            objectName: "connectionBaudRate"
            visible: own.serial
            enabled: !own.held
            width: Math.ceil(metrics.advanceWidth("00000000")) + leftPadding + rightPadding + 4
            listName: qsTr("Usual baud rates")
            choices: ["9600", "19200", "38400", "57600", "115200", "230400", "460800", "921600", "1000000", "2000000"]
                     .map(rate => ({ value: rate, detail: "" }))
            validator: IntValidator { bottom: 1; top: 99999999 }
            inputMethodHints: Qt.ImhDigitsOnly
            onTextEdited: if (text.length > 0) own.type("baudRate", Number(text))
            onPicked: value => {
                own.type("baudRate", Number(value))
                own.keep()
            }
            onEditingFinished: own.keep()
            onAccepted: own.press()
            // Emptied and left, it says again what is used.
            onActiveFocusChanged: if (!activeFocus) own.show()
            Accessible.name: qsTr("Baud rate")
        }
        Label {
            objectName: "connectionLink"
            visible: !!(own.given || (own.link && !own.serial))
            width: own.where
            height: Type.controlHeight
            text: own.given ? own.given.label : own.link ? own.link.label : ""
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        Button {
            id: button
            objectName: "connectionButton"
            readonly property var words: [qsTr("Connect"), qsTr("Cancel"), qsTr("Disconnect")]
            readonly property bool looks: !!bar.session && bar.session.lookingFor.length > 0
            // One width for all three, so that nothing beside it moves; the longer words of a break only while they stand there.
            width: Math.ceil(Math.max(metrics.advanceWidth(text), ...words.map(each => metrics.advanceWidth(each)))) + leftPadding + rightPadding + 2
            enabled: !!bar.session
            // Connected again a refused device is refused again: the one thing to press is Save.
            highlighted: !own.held && !own.refused
            text: looks ? qsTr("Stop looking") : words[!own.held ? 0 : bar.session.trying ? 1 : 2]
            onClicked: own.held ? bar.session.close() : own.press()
        }
        Label {
            id: standing
            objectName: "connectionState"
            width: own.said
            height: Math.max(Type.controlHeight, own.stateAlone ? implicitHeight : 0)
            readonly property string words: !bar.session ? ""
                : own.connected ? (bar.session.shownName.length > 0 ? qsTr("Connected to %1").arg(bar.session.shownName)
                                   : own.naming ? qsTr("Connected") : qsTr("Connected, no name"))
                : bar.session.lookingFor.length > 0 ? qsTr("Looking for %1…").arg(bar.session.lookingFor)
                : bar.session.trying ? (own.problem.length > 0 ? qsTr("Trying again…") : qsTr("Connecting…"))
                : own.held ? qsTr("Connected, without values")
                : own.refused ? qsTr("Refused by this program") : qsTr("Not connected")
            text: own.percent < 0 || bar.session.connected || !bar.session.trying ? words : Panels.fill(qsTr("%1 %L2 %", "Connecting… 40 %"), words, own.percent)
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
            wrapMode: own.stateAlone ? Text.Wrap : Text.NoWrap
            maximumLineCount: own.stateAlone ? 3 : 1
            elide: Text.ElideRight
            color: !own.connected ? Theme.textSecondary : own.missing.length > 0 ? Theme.textPrimary : Theme.success
            // Not each per cent.
            onWordsChanged: if (own.begun) Accessible.announce(words)
            HoverHandler { id: over }
            readonly property string lost: own.lostWords
            Accessible.description: lost
            ToolTip.visible: over.hovered && ToolTip.text.length > 0
            ToolTip.text: [truncated ? text : "", lost].filter(each => each.length > 0).join("\n")
        }
        RowLayout {
            id: extras
            objectName: "connectionExtras"
            width: Math.min(implicitWidth, own.room)
            height: Math.max(implicitHeight, implicitWidth > 0 ? Type.controlHeight : 0)
            spacing: own.gap
        }
        Label {
            objectName: "connectionMissing"
            visible: own.missing.length > 0
            width: own.room
            text: own.missing.length > 0 ? qsTr("This device has no %1").arg(own.names(own.missing)) : ""
            textFormat: Text.PlainText
            color: Theme.warning
            wrapMode: Text.Wrap
            Accessible.description: own.missing.join(", ")
            HoverHandler { id: overMissing }
            ToolTip.visible: overMissing.hovered && own.missing.length > 4
            ToolTip.text: own.missing.join("\n")
        }
        Label {
            objectName: "connectionProblem"
            visible: text.length > 0
            width: own.room
            text: own.refused ? "" : own.problem
            textFormat: Text.PlainText
            color: Theme.warning
            wrapMode: Text.Wrap
        }
        Loader {
            // A program that uses its device by names never has one.
            active: own.refused
            visible: active
            width: own.room
            sourceComponent: TelemetryRefusal { session: bar.session }
        }
        Label {
            objectName: "connectionHint"
            visible: text.length > 0
            width: own.room
            text: !own.serial || own.held || own.problem.length > 0 ? ""
                : own.link.portName.length === 0
                  ? (!own.portsKnown ? qsTr("Looking for ports…")
                     : own.ports.length === 0 ? qsTr("No serial port on this computer. Plug the device in, or type the port's name.") : "")
                : !own.portsKnown || own.listed(own.link.portName) ? ""
                : qsTr("The computer does not list this port now. Plug the device in, or choose another.")
            color: Theme.textSecondary
            wrapMode: Text.Wrap
        }
    }
}
