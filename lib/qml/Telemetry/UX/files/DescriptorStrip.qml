// The Descriptor's current row in full, under the tree (DV-2): its path; what
// it is, with its type, access and ID; and two lines of what is declared for
// it, which no column has to hold. Always as high, whatever the row, so the
// tree never jumps; a longer list scrolls in its two lines and can be
// selected. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: strip
    objectName: "descriptorStrip"

    // The current row as DescriptorContent.about() gives it, empty for none,
    // and the words for its kind and access.
    property var about: ({})
    property var words: null
    // Esc in the text: the keys go back to the tree.
    signal leave()

    readonly property bool chosen: !!about && about.path !== undefined
    readonly property real lineHeight: Math.ceil(metrics.height)
    implicitHeight: 1 + 2 * Type.tight + 4 * lineHeight

    FontMetrics { id: metrics; font.family: Type.fixedFamily; font.pointSize: Type.caption }

    Rectangle {
        width: parent.width
        height: 1
        color: Theme.outlineVariant
    }
    Label {
        objectName: "descriptorStripPath"
        x: Type.padding
        y: 1 + Type.tight
        width: strip.width - 2 * Type.padding
        height: strip.lineHeight
        visible: strip.chosen
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
        color: Theme.textPrimary
        text: strip.chosen ? strip.about.path : ""
    }
    Label {
        objectName: "descriptorStripKind"
        x: Type.padding
        y: 1 + Type.tight + strip.lineHeight
        width: strip.width - 2 * Type.padding
        height: strip.lineHeight
        visible: strip.chosen
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pointSize: Type.caption
        color: Theme.textSecondary
        text: !strip.chosen || !strip.words ? ""
            : [strip.words.kind(strip.about.kind, strip.about.shownKind, strip.about.name), strip.about.type,
               strip.words.access(strip.about.mark),
               strip.about.idText ? qsTr("ID %1 (%2)").arg(strip.about.idText).arg(strip.about.idWire) : ""]
              .filter(part => part.length > 0).join(" · ")
    }
    Flickable {
        id: flick
        // With no row, the invitation takes the strip from its first line.
        x: Type.padding
        y: 1 + Type.tight + (strip.chosen ? 2 : 0) * strip.lineHeight
        width: strip.width - 2 * Type.padding
        height: 2 * strip.lineHeight
        clip: true
        contentWidth: width
        contentHeight: facts.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        // The mouse selects the text; touch and the wheel scroll it.
        acceptedButtons: Qt.NoButton
        ScrollBar.vertical: ScrollBar {
            id: bar
            policy: flick.contentHeight > flick.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }
        TextEdit {
            id: facts
            objectName: "descriptorStripFacts"
            // Room for the bar kept, so that its coming never re-wraps the text.
            width: flick.width - bar.width
            readOnly: true
            selectByMouse: true
            selectByKeyboard: true
            activeFocusOnTab: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            font.family: Type.fixedFamily
            font.pointSize: Type.caption
            color: Theme.textSecondary
            selectionColor: Theme.selectionFill
            selectedTextColor: Theme.selectedForeground
            text: !strip.chosen ? qsTr("Choose a row to see all that is declared for it.")
                : strip.about.kind === "group" ? strip.about.countText
                : strip.about.facts || qsTr("No unit, range, step or default is given.")
            Accessible.name: qsTr("What is declared")
            // Another row's text starts at its top.
            onTextChanged: flick.contentY = 0
            onCursorRectangleChanged: {
                if (!activeFocus)
                    return
                const top = cursorRectangle.y, bottom = top + cursorRectangle.height
                if (top < flick.contentY)
                    flick.contentY = top
                else if (bottom > flick.contentY + flick.height)
                    flick.contentY = bottom - flick.height
            }
            Keys.onEscapePressed: strip.leave()
        }
    }
    Rectangle {
        x: flick.x - Type.tight
        y: flick.y - 1
        width: flick.width + 2 * Type.tight
        height: flick.height + 2
        visible: facts.activeFocus
        color: "transparent"
        radius: Type.radius
        border.width: 2
        border.color: Theme.focusRing
    }
}
