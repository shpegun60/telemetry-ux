// Details' status line (DE-3): what happened last, or what is happening, once,
// on a line of its own under the title at every width. It keeps the height of
// one line, a longer text takes a second, beside links more, and past those
// the tooltip has the whole. A failure has its glyph and the reason in the primary text colour. What was
// typed and has no place now has two links beside it: one puts it in, one leaves it out. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: status
    objectName: "endpointStatus"
    property string words: ""
    property bool failed: false
    property bool warning: false
    property string tip: ""
    property bool typedBefore: false
    property bool typedWaits: false
    signal typedTaken()
    signal typedLeft()
    // An action that ended says its time once more in the accent.
    readonly property bool canFlash: statusTime.text.length > 0 && statusTime.fits
    readonly property bool flashing: statusFlash.running
    function flash() { statusFlash.restart() }

    // A link is taller than a line of the words: the sign, the first line and the links have one middle.
    readonly property real firstRow: typedWaits ? Math.max(statusLine.lineHeightPixels, leaveLink.implicitHeight) : statusLine.lineHeightPixels

    spacing: Type.spacing
    ErrorGlyph {
        objectName: "endpointStatusGlyph"
        visible: status.failed || status.warning
        color: status.warning ? Theme.warning : Theme.error
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: Math.max(0, (status.firstRow - height) / 2)
    }
    Label {
        id: statusLine
        objectName: "endpointStatusLine"
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: Math.round((status.firstRow - lineHeightPixels) / 2)
        Layout.minimumHeight: Math.ceil(lineHeightPixels)
        readonly property real lineHeightPixels: statusMetrics.height
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        // Beside the links it is narrow, and what they are about is read before one is pressed.
        maximumLineCount: status.typedWaits ? 5 : 2
        elide: Text.ElideRight
        font.pointSize: Type.caption
        text: status.words
        color: status.failed || status.warning ? Theme.textPrimary : Theme.textSecondary
        Accessible.name: text
        Accessible.description: status.tip
        FontMetrics { id: statusMetrics; font: statusLine.font }
        HoverHandler { id: statusHover }
        PlainToolTip {
            delay: 700
            visible: statusHover.hovered && (status.tip.length > 0 || statusLine.truncated)
            text: statusLine.truncated ? statusLine.text + (status.tip.length > 0 ? "\n" + status.tip : "") : status.tip
        }
        // The time, flashed once in the accent when an action ends: the whole
        // line once more, seen through a window over the time alone. The same
        // text laid out the same way, so its glyphs lie on the line's own; a
        // text of the time only, put where the words before it end, stood up
        // to a pixel beside them.
        Item {
            id: statusTime
            objectName: "endpointStatusTime"
            readonly property var found: /\b\d{1,2}:\d{2}:\d{2}\b/.exec(statusLine.text)
            readonly property bool fits: statusLine.lineCount === 1 && !statusLine.truncated
            readonly property string text: found ? found[0] : ""
            // The window ends in the spaces around the time.
            x: found && found.index > 0 ? Math.floor(beforeTime.advanceWidth) - 1 : 0
            width: found ? Math.ceil(throughTime.advanceWidth) + 1 - x : 0
            height: statusLine.height
            clip: true
            opacity: 0
            visible: text.length > 0 && fits
            Accessible.ignored: true
            Label {
                x: -statusTime.x
                width: statusLine.width
                height: statusLine.height
                textFormat: Text.PlainText
                wrapMode: statusLine.wrapMode
                maximumLineCount: statusLine.maximumLineCount
                elide: statusLine.elide
                font: statusLine.font
                text: statusLine.text
                // Not there at rest: the words are on the line once.
                visible: status.flashing
                color: Theme.accent
                Accessible.ignored: true
            }
            TextMetrics {
                id: beforeTime
                font: statusLine.font
                text: statusTime.found ? statusLine.text.substring(0, statusTime.found.index) : ""
            }
            TextMetrics {
                id: throughTime
                font: statusLine.font
                text: beforeTime.text + statusTime.text
            }
        }
        OpacityAnimator {
            id: statusFlash
            target: statusTime
            from: 1
            to: 0
            duration: Motion.flash
            easing.type: Easing.InQuad
        }
    }
    LinkButton {
        objectName: "useTypedButton"
        visible: status.typedBefore
        text: qsTr("Put it in")
        font.pointSize: Type.caption
        Layout.alignment: Qt.AlignTop
        Accessible.description: qsTr("As if typed now. Nothing is sent.")
        onClicked: status.typedTaken()
        PlainToolTip {
            delay: 700
            visible: parent.hovered
            text: qsTr("As if typed now. Nothing is sent.")
        }
    }
    LinkButton {
        id: leaveLink
        objectName: "dropTypedButton"
        visible: status.typedWaits
        text: qsTr("Leave it out")
        font.pointSize: Type.caption
        Layout.alignment: Qt.AlignTop
        Accessible.description: qsTr("It goes from here, and stays in the Log.")
        onClicked: status.typedLeft()
        PlainToolTip {
            delay: 700
            visible: parent.hovered
            text: qsTr("It goes from here, and stays in the Log.")
        }
    }
}
