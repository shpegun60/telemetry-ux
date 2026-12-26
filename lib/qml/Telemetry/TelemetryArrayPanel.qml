// The device's arrays as pictures, one at a time, as an oscilloscope shows
// them: the samples of a signal as a line, the lines of a spectrum as bars. A
// person chooses the array, how often it is read, and holds a snapshot to look
// at it. What one step of it is a device does not say: typed under the graph,
// "0.1 ms" or "50 Hz", the axis, the cursor and what is copied speak in it. Not
// typed, a number stands at its place in the array: 0, 1, 2.
//
//   TelemetryArrayPanel { id: arrays; session: dev; path: "scope/Samples" }
//   Settings { property alias looks: arrays.looks } // import QtCore: what was typed is kept
//
// It reads only while it can be seen: in a tab behind another or in a minimised
// window nothing is asked of the device, and it goes on by itself when it is in
// front again. One snapshot is asked for at a time, and between two of them the
// connection is left to the rest of the window for as long as one takes.
//
// May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Telemetry.UX

ThemedPane {
    id: panel
    property TelemetrySession session: null
    // The array shown: as every panel writes and copies paths. A person's choice
    // is written here too.
    property alias path: numbers.path
    // How often it is read, in milliseconds, and whether it is held still.
    property alias interval: numbers.interval
    property bool paused: false
    // What a person said of each array, by its path; the panel does not keep it
    // when it goes, a program that wants it back gives it here:
    // {"scope/Samples": {step: "0.1 ms"}, "scope/Lines": {step: "50 Hz", bars: true}}
    property var looks: ({})
    // A person changed looks: the time to keep them.
    signal looksEdited()
    // The TelemetryArray it reads: its values, unit, readAt.
    readonly property alias array: numbers
    // Why there is nothing to see, in words; "" when there is.
    readonly property string problem: !session || !session.connected && numbers.count === 0
            ? (session && session.connecting ? qsTr("Connecting…")
               : session && session.refused ? qsTr("This program refuses the device.") : qsTr("No device is connected."))
        : path.length === 0 ? (session.connected && session.arrayPaths.length === 0
                               ? qsTr("This device has no arrays of numbers.")
                               : qsTr("Choose an array above to see it as a picture."))
        : numbers.problem

    // The panel's own.
    QtObject {
        id: own
        // In a tab in front, in a window that is not minimised.
        readonly property bool inSight: panel.visible && panel.width > 0 && panel.height > 0 && !!panel.Window.window
                                        && panel.Window.window.visible && panel.Window.window.visibility !== Window.Minimized
        readonly property var look: panel.looks && panel.looks[panel.path] ? panel.looks[panel.path] : ({})
        readonly property bool bars: look.bars === true
        function setLook(step, bars) {
            if (panel.path.length === 0)
                return
            const all = {}
            for (const each in panel.looks)
                if (each !== panel.path)
                    all[each] = panel.looks[each]
            if (step.length > 0 || bars)
                all[panel.path] = bars ? { step: step, bars: true } : { step: step }
            panel.looks = all
            panel.looksEdited()
        }
        function setBars(on) {
            if (on !== bars)
                setLook(typed.text, on)
        }
        // The snapshot as text for a spreadsheet, the places in the first column.
        function copy() {
            const text = typed.table(numbers)
            if (text.length === 0)
                return
            Clipboard.setText(text)
            said.show(numbers.count === 1 ? qsTr("Copied 1 number") : qsTr("Copied %L1 numbers").arg(numbers.count))
        }
        function timeText(date) {
            return Qt.formatTime(date, "HH:mm:ss.zzz")
        }
        // How far apart the last readings came: on a slow line not as asked.
        property var times: []
        readonly property real period: times.length < 4 ? 0 : (times[times.length - 1] - times[0]) / (times.length - 1)
        readonly property bool behind: period > numbers.interval * 1.25 + 20
        function note(date) {
            const at = date.getTime()
            if (numbers.active && at > 0)
                times = times.concat([at]).slice(-6)
        }
    }

    baseFill: Theme.surfaceWindow
    padding: Type.padding
    background: Rectangle { color: panel.palette.base }

    TelemetryArray {
        id: numbers
        session: panel.session
        interval: 500
        // Held before the first numbers came, there would be nothing to hold.
        active: own.inSight && (!panel.paused || count === 0 && status !== Telemetry.Failed)
        onValuesChanged: own.note(readAt)
        onPathChanged: { own.times = []; stepField.reset() }
        onActiveChanged: own.times = []
        onIntervalChanged: own.times = []
    }
    TelemetryArrayStep {
        id: typed
        objectName: "arrayStep"
        text: typeof own.look.step === "string" ? own.look.step : ""
        onTextChanged: stepField.reset()
    }
    TelemetryArrayStep {
        id: draft
        text: stepField.text
    }

    contentItem: ColumnLayout {
        spacing: Type.spacing
        // The bar, on as many lines as it needs: which array first, then how it
        // is drawn, then how it is read.
        Flow {
            id: bar
            objectName: "arrayBar"
            Layout.fillWidth: true
            spacing: Type.groupSpacing
            readonly property real rest: drawn.implicitWidth + readAs.implicitWidth + 2 * spacing
            ArrayChooser {
                id: chooser
                objectName: "arrayChooser"
                // The room the rest leaves, or a line of its own.
                width: bar.width - bar.rest >= Type.bodyPixels * 14 ? Math.min(bar.width - bar.rest, Type.bodyPixels * 28) : bar.width
                path: panel.path
                paths: panel.session ? panel.session.arrayPaths : []
                emptyText: !panel.session || !panel.session.connected ? qsTr("Connect to a device to see its arrays.")
                                                                     : qsTr("This device has no arrays of numbers.")
                accepts: typedPath => !!panel.session && panel.session.provider.declarations.properties(typedPath).array === typedPath
                onChosen: path => panel.path = path
            }
            Row {
                id: drawn
                height: Type.controlHeight
                spacing: Type.groupSpacing
                Row {
                    objectName: "arrayForms"
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Drawn as")
                    ButtonGroup { id: forms }
                    Repeater {
                        id: formButtons
                        model: [
                            { bars: false, name: "arrayLine", text: qsTr("Line"), tip: qsTr("One line through the numbers, as a signal") },
                            { bars: true, name: "arrayBars", text: qsTr("Bars"), tip: qsTr("A bar from zero for each number, as a spectrum") }
                        ]
                        delegate: Button {
                            required property var modelData
                            objectName: modelData.name
                            width: implicitContentWidth + leftPadding + rightPadding
                            height: Type.controlHeight
                            verticalPadding: 0
                            font.pointSize: Type.caption
                            enabled: panel.path.length > 0
                            text: modelData.text
                            checkable: true
                            checked: own.bars === modelData.bars
                            flat: !checked
                            ButtonGroup.group: forms
                            // One Tab stop for the two, as List | Tree of the Watchlist.
                            focusPolicy: checked || activeFocus ? Qt.StrongFocus : Qt.ClickFocus
                            Accessible.role: Accessible.RadioButton
                            Accessible.description: modelData.tip
                            onClicked: choose(modelData.bars)
                            function choose(bars) {
                                own.setBars(bars)
                                // A click unties `checked` from what is chosen.
                                for (let at = 0; at < formButtons.count; ++at) {
                                    const button = formButtons.itemAt(at)
                                    button.checked = Qt.binding(() => own.bars === button.modelData.bars)
                                }
                                formButtons.itemAt(bars ? 1 : 0).forceActiveFocus(Qt.TabFocusReason)
                            }
                            Keys.onLeftPressed: choose(false)
                            Keys.onRightPressed: choose(true)
                            ToolTip.visible: hovered || visualFocus
                            ToolTip.delay: 700
                            ToolTip.text: modelData.tip
                        }
                    }
                }
                Label {
                    objectName: "arrayCount"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: numbers.count > 0
                    text: numbers.count === 1 ? qsTr("1 number") : qsTr("%L1 numbers").arg(numbers.count)
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
            }
            Row {
                id: readAs
                height: Type.controlHeight
                spacing: Type.spacing
                Button {
                    id: hold
                    objectName: "arrayPause"
                    // As wide as the longer of its two words.
                    TextMetrics { id: pauseMetrics; font: hold.font; text: qsTr("Pause") }
                    TextMetrics { id: resumeMetrics; font: hold.font; text: qsTr("Resume") }
                    width: Math.ceil(Math.max(pauseMetrics.advanceWidth, resumeMetrics.advanceWidth)) + leftPadding + rightPadding
                    height: Type.controlHeight
                    verticalPadding: 0
                    text: panel.paused ? qsTr("Resume") : qsTr("Pause")
                    onClicked: panel.paused = !panel.paused
                    ToolTip.visible: hovered
                    ToolTip.delay: 700
                    ToolTip.text: panel.paused ? qsTr("Read it again and again") : qsTr("Hold this snapshot to look at it")
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Every")
                    font.pointSize: Type.caption
                    color: Theme.textMuted
                }
                ComboBox {
                    id: every
                    objectName: "arrayInterval"
                    readonly property var steps: {
                        const known = [100, 200, 500, 1000, 2000, 5000, 10000]
                        return known.indexOf(panel.interval) >= 0 ? known : known.concat([panel.interval]).sort((a, b) => a - b)
                    }
                    height: Type.controlHeight
                    implicitContentWidthPolicy: ComboBox.WidestText
                    model: steps.map(ms => ms < 1000 ? qsTr("%L1 ms").arg(ms) : qsTr("%L1 s").arg(ms / 1000))
                    currentIndex: steps.indexOf(panel.interval)
                    onActivated: index => {
                        panel.interval = steps[index]
                        currentIndex = Qt.binding(() => steps.indexOf(panel.interval))
                    }
                    Accessible.name: qsTr("How often a snapshot is read")
                }
                IconToolButton {
                    objectName: "arrayCopy"
                    iconName: "copy"
                    text: qsTr("Copy the numbers")
                    shortcutText: qsTr("Ctrl+C")
                    note: qsTr("As text for a spreadsheet, each with its place.")
                    enabled: numbers.count > 0
                    disabledReason: qsTr("nothing is read yet")
                    onClicked: own.copy()
                }
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: Type.bodyPixels * 6
            TelemetryArrayPlot {
                id: plot
                objectName: "arrayPlot"
                anchors.fill: parent
                // With numbers to draw; its own words stand on the last ones of an
                // array that cannot be read any more.
                visible: panel.path.length > 0 && numbers.count > 0
                array: numbers
                step: typed.step
                stepUnit: typed.unit
                form: own.bars ? TelemetryArrayPlot.Bars : TelemetryArrayPlot.Line
                Keys.onPressed: event => {
                    if (event.matches(StandardKey.Copy)) {
                        own.copy()
                        event.accepted = true
                    }
                }
            }
            Label {
                objectName: "arrayPanelProblem"
                visible: !plot.visible
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 2 * Type.padding)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: panel.problem.length > 0 ? panel.problem : qsTr("Waiting for the first reading…")
                color: Theme.textSecondary
            }
        }
        // Under the graph, where the axis is: what a step of it is, and when the
        // snapshot was taken.
        Flow {
            id: foot
            visible: panel.path.length > 0
            Layout.fillWidth: true
            spacing: Type.groupSpacing
            Row {
                height: Type.controlHeight
                spacing: Type.spacing
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("One step is")
                    font.pointSize: Type.caption
                    color: Theme.textMuted
                }
                TextField {
                    id: stepField
                    objectName: "arrayStepField"
                    // Left or entered with what is no step: it stays, and says why.
                    property bool refused: false
                    function reset() {
                        text = typed.text
                        refused = typed.problem.length > 0
                    }
                    function finish() {
                        const step = text.trim()
                        refused = draft.problem.length > 0
                        if (!refused && step !== typed.text)
                            own.setLook(step, own.bars)
                    }
                    // As wide as its two examples.
                    TextMetrics { id: exampleMetrics; font: stepField.font; text: stepField.placeholderText }
                    width: Math.ceil(exampleMetrics.advanceWidth) + leftPadding + rightPadding + Type.spacing
                    height: Type.controlHeight
                    placeholderText: qsTr("0.1 ms, 50 Hz")
                    onTextEdited: refused = false
                    onAccepted: finish()
                    onActiveFocusChanged: if (!activeFocus) finish()
                    Keys.onEscapePressed: event => {
                        event.accepted = text !== typed.text || refused
                        reset()
                    }
                    Accessible.name: qsTr("What one step of the array is, with its unit")
                    Accessible.description: stepWords.text
                    ToolTip.visible: hovered && !activeFocus
                    ToolTip.delay: 700
                    ToolTip.text: qsTr("How far a number is from the next: 0.1 ms or 1/6400 s for samples, 50 Hz for a spectrum. The device does not say it.")
                }
            }
            Row {
                height: Type.controlHeight
                spacing: Type.tight
                ErrorGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: stepField.refused
                }
                Label {
                    id: stepWords
                    objectName: "arrayStepWords"
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, foot.width - Type.iconSize)
                    wrapMode: Text.Wrap
                    font.pointSize: Type.caption
                    color: stepField.refused ? Theme.error : Theme.textMuted
                    text: stepField.refused ? draft.problem
                        : typed.known ? "" : qsTr("Not typed: the axis has each number's place.")
                    visible: text.length > 0
                }
            }
            Label {
                id: said
                objectName: "arrayTime"
                height: Type.controlHeight
                verticalAlignment: Text.AlignVCenter
                property string message: ""
                function show(words) {
                    message = words
                    sayTime.restart()
                    Accessible.announce(words)
                }
                Timer { id: sayTime; interval: 2500; onTriggered: said.message = "" }
                visible: text.length > 0
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: message.length > 0 ? message
                    : numbers.count === 0 ? ""
                    : panel.paused ? qsTr("Paused. Read at %1").arg(own.timeText(numbers.readAt))
                    : !numbers.available ? qsTr("Last read at %1").arg(own.timeText(numbers.readAt))
                    : own.behind ? qsTr("Read at %1, every %L2 s: the connection takes no more").arg(own.timeText(numbers.readAt))
                                        .arg((own.period / 1000).toFixed(2))
                    : qsTr("Read at %1").arg(own.timeText(numbers.readAt))
            }
        }
    }
}
