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
        property var settings: null
        property string name: ""
        property TelemetrySession keeper: null
        // The way to the device as the program itself says it. What a person chose is kept together with it, and
        // is for a program that still says the same: one that names another address now, or a new program of an
        // old name, begins at its own.
        property string written: ""
        property TelemetrySession writer: null

        // Widths, so that every word fits: all on one line, or the way to the device over
        // the button and the state, or the fields under the way too, or the program's own
        // controls on a line of theirs.
        readonly property real gap: Type.groupSpacing
        readonly property real room: Math.floor(bar.availableWidth)
        readonly property real least: Math.round(Type.bodyPixels * 8.5)
        // The state's own words, a long name of a device only so far; then it is cut and hovered.
        readonly property real stateLeast: Math.round(Math.max(Type.bodyPixels * 12,
            Math.min(Type.bodyPixels * 24, metrics.advanceWidth(standing.text) + 2)))
        readonly property real extra: extras.implicitWidth > 0 ? Math.ceil(extras.implicitWidth) + gap : 0
        readonly property real beside: serial ? baud.width + gap : link || given ? 0 : port.width + gap
        readonly property real wayWidth: wayBox.visible ? Math.ceil(wayBox.implicitWidth) + gap : 0
        readonly property real fields: wayWidth + least + beside
        readonly property real tail: button.width + gap + stateLeast + extra
        readonly property real needed: fields + gap + tail
        readonly property bool oneLine: needed <= room
        readonly property bool wayAlone: wayBox.visible && fields > room
        readonly property bool extrasAlone: extra > 0 && tail > room
        readonly property real where: Math.max(0, oneLine ? Math.min(Math.round(Type.bodyPixels * 16), least + room - needed)
            : room - beside - (wayAlone ? 0 : wayWidth))
        readonly property real said: Math.max(0, oneLine ? room - wayWidth - where - beside - gap - button.width - gap - extra
            : room - button.width - gap - (extrasAlone ? 0 : extra))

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
            const before = target()
            // It has its device, or looks for the one the program named: what was kept is for another time.
            if (!held || first && keeper.autoConnect && !keeper.connected)
                recall()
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
            for (let at = 0; at < ways.length; ++at) {
                const link = ways[at]
                if (link.portName === undefined || link.baudRate === undefined)
                    continue
                const was = stored("serialPort" + (at + 1), null) ?? null
                if (was !== null) {
                    settle(link)
                    link.portName = String(was)
                }
                link.baudRate = Number(stored("baudRate" + (at + 1), link.baudRate))
            }
            choose()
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
            if (Number(port.text) !== keeper.port)
                port.text = keeper.port
            if (!serial || !link)
                return
            if (serialPort.text !== link.portName)
                serialPort.text = link.portName
            if (Number(baud.text) !== link.baudRate)
                baud.text = link.baudRate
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
        TextField {
            id: address
            objectName: "connectionAddress"
            visible: !own.link && !own.given
            enabled: !own.held
            width: own.where
            placeholderText: qsTr("Address")
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onTextEdited: if (bar.session) bar.session.host = text
            onEditingFinished: own.keep()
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
            readonly property string words: choices.find(choice => own.same(choice.value, text))?.detail ?? ""
            visible: own.serial
            enabled: !own.held
            width: own.where
            // Room for what each port is, whatever the field's own width.
            listWidth: Math.max(width, Math.min(bar.width, Math.round(Type.bodyPixels * 28)))
            placeholderText: qsTr("Choose a port")
            listName: qsTr("Ports on this computer")
            noChoices: own.portsKnown ? qsTr("No serial port on this computer") : qsTr("Looking for ports…")
            same: own.same
            choices: Array.from(own.ports, (name, at) => ({ value: name, detail: (own.link?.portDescriptions ?? [])[at] ?? "" }))
            inputMethodHints: Qt.ImhNoPredictiveText
            onListOpening: own.look()
            onTextEdited: own.choosePort(text)
            onPicked: value => {
                own.choosePort(value)
                own.keep()
            }
            onEditingFinished: own.keep()
            onAccepted: own.press()
            Accessible.name: qsTr("Serial port")
            Accessible.description: words
            HoverHandler { id: overPort }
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
            // One width for all three, so that nothing beside it moves.
            width: Math.ceil(Math.max(...words.map(each => metrics.advanceWidth(each)))) + leftPadding + rightPadding + 2
            enabled: !!bar.session
            // Connected again a refused device is refused again: the one thing to press is Save.
            highlighted: !own.held && !own.refused
            text: words[!own.held ? 0 : bar.session.trying ? 1 : 2]
            onClicked: own.held ? bar.session.close() : own.press()
        }
        Label {
            id: standing
            objectName: "connectionState"
            width: own.said
            height: Type.controlHeight
            text: !bar.session ? ""
                : own.connected ? (bar.session.deviceName.length > 0 ? qsTr("Connected to %1").arg(bar.session.deviceName)
                                   : own.naming ? qsTr("Connected") : qsTr("Connected, without a name"))
                : bar.session.trying ? (own.problem.length > 0 ? qsTr("Trying again…") : qsTr("Connecting…"))
                : own.held ? qsTr("Connected, without values")
                : own.refused ? qsTr("Refused by this program") : qsTr("Not connected")
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: !own.connected ? Theme.textSecondary : own.missing.length > 0 ? Theme.textPrimary : Theme.success
            onTextChanged: if (own.begun) Accessible.announce(standing.text)
            HoverHandler { id: over }
            ToolTip.visible: over.hovered && truncated
            ToolTip.text: text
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
