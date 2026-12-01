// The Plot's "+ Value" (WL-10b): the last chip of the legend row, chip
// height, "+ Value". A click, Enter on it, or Insert with the Plot focused
// turns it into the one "+" row (PathAddRow) with the Plot's mask - groups,
// Fields and values a curve can draw - at least 18 × the body size, on a line
// of its own when the row has no room. What it plots joins the Watchlist, as
// a drop does, in one step. The line under it shows the colour the next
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
    // The Plot it adds to (TracePlot), and its provider.
    required property var plot
    property var provider: null
    // The host has several Plots (LP-2): Ctrl+Enter plots in a new one.
    property bool newPlotAvailable: false
    signal newPlot(var lines)
    readonly property bool usable: !!provider && typeof provider.plotPaths === "function" && provider.connected !== false
    readonly property int plotted: plot && plot.plotted ? plot.plotted.length : 0
    readonly property int limit: plot ? plot.traceLimit : 16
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

    // At rest: the chip.
    Rectangle {
        id: rest
        objectName: "plotAddChipRest"
        visible: !chip.open
        implicitWidth: restText.implicitWidth + Type.padding * 2
        height: Type.chipHeight
        radius: height / 2
        color: restHover.hovered && chip.usable ? Theme.stateHover : "transparent"
        border.width: chip.activeFocus ? 2 : 1
        border.color: chip.activeFocus ? Theme.focusRing : Theme.outlineVariant
        Label {
            id: restText
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: chip.full ? qsTr("+ Value · %L1 of %L2").arg(chip.plotted).arg(chip.limit) : qsTr("+ Value")
            font.pointSize: Type.caption
            color: chip.usable ? Theme.textSecondary : Theme.textDisabled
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
            provider: chip.provider
            curveColors: chip.plot ? chip.plot.curveColors : []
            Layout.fillWidth: true
            plusX: 0
            plusWidth: Type.iconSize
            restText: qsTr("Value")
            placeholderText: qsTr("power/phaseA/Voltage, or a group")
            accessibleName: qsTr("Plot a value")
            accessibleDescription: qsTr("Type a path. Tab completes a segment; Enter plots it, or every value of a group, and adds it to the Watchlist.")
            idleWords: chip.full ? qsTr("This Plot is full: take a curve off with ×.") : ""
            onLeaveUp: chip.plot.forceActiveFocus()
            adapter: QtObject {
                function add(lines) {
                    const result = chip.provider.plotPaths(lines)
                    if (!result)
                        return null
                    const ok = result.status === "ok" && result.added > 0
                    const words = result.message || result.refusal || ""
                    if (words.length > 0)
                        chip.plot.tell(words, ok ? "plotted" : "refusal")
                    return { notice: words, undoable: ok, serial: ok ? result.serial || 0 : 0, clear: ok, refused: !ok }
                }
                // Ctrl+Enter: in a new Plot, where the host has several.
                function ctrlEnter(check) {
                    if (check.status !== "adds")
                        return false
                    if (!chip.newPlotAvailable) {
                        chip.plot.tell(qsTr("A new Plot needs several Plots in the window; this window has one. Enter plots here."), "refusal")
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
