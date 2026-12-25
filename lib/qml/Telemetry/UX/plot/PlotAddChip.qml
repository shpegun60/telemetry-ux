// The Plot's "+ Value" (WL-10b): the last chip of the legend row, chip
// height, "+ Value". A click, Enter on it, or Insert with the Plot focused
// turns it into the one "+" row (PathAddRow) with the Plot's mask - groups,
// Fields and values a curve can draw - at least 18 × the body size, on a line
// of its own when the row has no room. What it plots is read for the Plot
// where the Watchlist does not read it (RD-1a), as a drop is. The line under it shows the colour the next
// curve takes, the Plot's next free palette place; past 8 curves it warns,
// and plotting them in a new Plot (Ctrl+Enter) is offered, off with its
// reason while the window has one Plot. Full, the chip says "16 of 16" and
// opens to why. With no device it is off and says so. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: chip
    objectName: "plotAddChip"
    // The TracePlot it is in, the PlotFeed it adds to, and the provider, which
    // lists the paths typed (a PathCompletionSource) and may be left out: the
    // feed defaults from it.
    required property var tracePlot
    property var provider: null
    property PlotFeed plot: provider && provider.plot ? provider.plot : null
    // The host has several Plots (LP-2): Ctrl+Enter plots in a new one.
    property bool newPlotAvailable: false
    signal newPlot(var lines)
    readonly property bool usable: !!plot && plot.canAdd && plot.connected
    readonly property int plotted: tracePlot && tracePlot.plotted ? tracePlot.plotted.length : 0
    readonly property int limit: tracePlot ? tracePlot.traceLimit : 16
    readonly property bool full: plotted >= limit
    readonly property bool open: addRow.editing
    // The room the legend row gives it.
    property real available: Type.bodyPixels * 30
    implicitWidth: open ? Math.max(Type.bodyPixels * 18, available) : rest.implicitWidth
    implicitHeight: open ? column.implicitHeight : Type.chipHeight
    activeFocusOnTab: !open
    function begin() {
        if (usable)
            addRow.begin()
    }
    Keys.onReturnPressed: begin()
    Keys.onEnterPressed: begin()
    Keys.onSpacePressed: begin()
    Accessible.role: open ? Accessible.Grouping : Accessible.Button
    Accessible.name: full ? qsTr("Add a value to the Plot, %L1 of %L2 curves").arg(plotted).arg(limit) : qsTr("Add a value to the Plot")
    Accessible.onPressAction: begin()

    // While a drop the Plot takes hovers it (DD-1): the chip is where the new
    // curves land - up to three hollow chips in the colours they will take,
    // then "+9". The count of curves, and their colours in palette order.
    property int landingCount: 0
    property var landingColors: []
    property bool reducedMotion: Motion.reduced
    readonly property bool landing: landingCount > 0 && !open
    readonly property bool landingMoving: landingEnter.running
    onLandingChanged: {
        if (landing && !reducedMotion)
            landingEnter.restart()
        else if (landing)
            landingRow.opacity = 1
    }
    // At rest: the chip.
    Rectangle {
        id: rest
        objectName: "plotAddChipRest"
        visible: !chip.open
        implicitWidth: (chip.landing ? landingRow.implicitWidth : restText.implicitWidth) + Type.padding * 2
        height: Type.chipHeight
        radius: height / 2
        color: restHover.hovered && chip.usable ? Theme.stateHover : "transparent"
        border.width: chip.activeFocus || chip.landing ? 2 : 1
        border.color: chip.activeFocus || chip.landing ? Theme.focusRing : Theme.outlineVariant
        Label {
            id: restText
            objectName: "plotAddChipText"
            visible: !chip.landing
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: chip.full ? qsTr("+ Value · %L1 of %L2").arg(chip.plotted).arg(chip.limit) : qsTr("+ Value")
            font.pointSize: Type.caption
            enabled: chip.usable
            color: enabled ? Theme.textSecondary : Theme.textDisabled
        }
        Row {
            id: landingRow
            objectName: "plotAddChipLanding"
            visible: chip.landing
            anchors.centerIn: parent
            spacing: Type.tight
            Accessible.role: Accessible.StaticText
            Accessible.name: chip.landingCount === 1 ? qsTr("1 new curve") : qsTr("%L1 new curves").arg(chip.landingCount)
            Repeater {
                model: chip.landingColors.slice(0, 3)
                delegate: Rectangle {
                    required property var modelData
                    objectName: "plotAddChipLandingCurve"
                    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                    width: Type.bodyPixels * 1.6
                    height: Math.round(Type.chipHeight * 0.5)
                    radius: height / 2
                    color: "transparent"
                    border.width: 2
                    border.color: modelData
                    Accessible.ignored: true
                }
            }
            Label {
                objectName: "plotAddChipLandingMore"
                visible: chip.landingCount > 3
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("+%L1").arg(chip.landingCount - 3)
                font.pointSize: Type.caption
                color: Theme.textSecondary
                Accessible.ignored: true
            }
            ParallelAnimation {
                id: landingEnter
                objectName: "plotAddChipLandingEnter"
                YAnimator { target: landingRow; from: (rest.height - landingRow.height) / 2 + 4; to: (rest.height - landingRow.height) / 2; duration: Motion.enter; easing.type: Easing.OutCubic }
                OpacityAnimator { target: landingRow; from: 0; to: 1; duration: Motion.enter; easing.type: Easing.OutCubic }
            }
        }
        HoverHandler { id: restHover }
        TapHandler { onTapped: chip.begin() }
        PlainToolTip {
            visible: restHover.hovered
            delay: 700
            text: !chip.usable ? qsTr("Connect to a device to plot its values.")
                : qsTr("Plot a value by its path (Insert)")
        }
    }
    ColumnLayout {
        id: column
        visible: chip.open
        width: chip.width
        spacing: 0
        PathAddRow {
            id: addRow
            objectName: "plotAddRow"
            namePrefix: "plotAdd"
            target: PathCompletion.Plot
            checker: chip.plot
            provider: chip.provider
            curveColors: chip.tracePlot ? chip.tracePlot.curveColors : []
            Layout.fillWidth: true
            plusX: 0
            plusWidth: Type.iconSize
            restText: qsTr("Value")
            placeholderText: qsTr("power/phaseA/Voltage, or a group")
            accessibleName: qsTr("Plot a value")
            accessibleDescription: qsTr("Type a path. Tab completes a segment; Enter plots it, or every value of a group, and adds it to the Watchlist.")
            idleWords: chip.full ? qsTr("This Plot is full: take a curve off with ×.") : ""
            onLeaveUp: chip.tracePlot.forceActiveFocus()
            adapter: QtObject {
                function add(lines) {
                    const result = chip.plot.addPaths(lines)
                    if (!result)
                        return null
                    const ok = result.status === "ok" && result.added > 0
                    const words = result.message || result.refusal || ""
                    if (words.length > 0)
                        chip.tracePlot.tell(words, ok ? "plotted" : "refusal")
                    return { notice: words, undoable: ok, serial: ok ? result.serial || 0 : 0, clear: ok, refused: !ok }
                }
                // Ctrl+Enter: in a new Plot, where the host has several.
                function ctrlEnter(check) {
                    if (check.status !== "adds")
                        return false
                    if (!chip.newPlotAvailable) {
                        chip.tracePlot.tell(qsTr("A new Plot needs several Plots in the window; this window has one. Enter plots here."), "refusal")
                        return true
                    }
                    chip.newPlot([addRow.text])
                    addRow.clear()
                    return true
                }
            }
        }
        // Past 8 curves: a new Plot for them, off with its reason while the
        // window has one Plot.
        RowLayout {
            objectName: "plotAddNewPlotRow"
            visible: addRow.check.newPlot === true
            Layout.leftMargin: addRow.textX
            spacing: Type.tight
            LinkButton {
                objectName: "plotAddNewPlot"
                text: qsTr("Plot in a new Plot (Ctrl+Enter)")
                enabled: chip.newPlotAvailable
                font.pointSize: Type.caption
                onClicked: {
                    chip.newPlot([addRow.text])
                    addRow.clear()
                }
            }
            Label {
                objectName: "plotAddNewPlotWhy"
                visible: !chip.newPlotAvailable
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("needs several Plots in the window, which come later")
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
        }
    }
}
