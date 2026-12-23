// One row of the Descriptor tree, as the Device tree draws it (DV-1): its kind's
// icon, the name, then what is declared for it in the view's columns (DV-2):
// its type - a named one in two tones - access, unit, range, step, default and
// ID; an empty cell says nothing is declared. A group's count starts where the
// first column does. The
// current row is highlighted, and framed while the tree has the keyboard. MIT.
//
// The Basic style is imported here only, where the row customises its look.
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

TreeViewDelegate {
    id: row
    indentation: Type.indent
    // A row starts as in every tree: the panel's padding, the indent, the
    // chevron's slot, the kind's glyph at once after it, a gap, the name.
    leftMargin: Type.padding
    spacing: 0
    indicator: TreeChevron { row: row }
    objectName: "descriptorRow"

    required property string name
    required property string kind
    required property string typeText
    required property string access
    // The model's mark, never derived from the (translatable) words.
    required property string accessMark
    required property int count
    required property int category
    // The Device tree's kind, for the icon: "group", "value", "struct", "array",
    // "command", "service".
    required property string shownKind
    // A group's count in its families' words: "7 Fields · 1 Command".
    required property string countText
    // What the descriptor declares for the value, and an endpoint's ID; empty
    // where there is none. facts is all of it as one phrase.
    required property string unit
    required property string range
    required property string step
    required property string defaultText
    required property string idText
    required property string facts

    // The view's columns: {id: {x, width}}, x from the row's left edge; an
    // id there is no room for is absent. unitJoined: the range carries the unit.
    property var cells: ({})
    property bool unitJoined: false
    // The words the row and the view's strip share.
    property var words: null
    readonly property bool container: kind === "group"
    readonly property color textColor: highlighted ? Theme.selectedForeground : Theme.textPrimary
    readonly property color detailColor: highlighted ? Theme.selectedForeground : Theme.textSecondary
    readonly property string mark: accessMark
    readonly property string accessWords: words ? words.access(mark) : ""
    // Where the first column starts, from the row's left edge; none leaves
    // the name the whole row.
    readonly property real firstColumn: {
        let first = width - Type.padding
        for (const id in cells)
            if (id !== "name")
                first = Math.min(first, cells[id].x)
        return first
    }

    signal contextMenuRequested(var index, real x, real y)

    implicitWidth: treeView.width
    implicitHeight: Type.rowHeight
    // The cells stand midway: the style pads a row from its content's height.
    topPadding: 0
    bottomPadding: 0
    rightPadding: Type.padding
    text: name
    highlighted: current

    // The kind in words, as the glyph shows it (NT-1).
    readonly property string kindWord: words ? words.kind(kind, shownKind, name) : ""
    Accessible.name: container ? qsTr("%1, %2, %3").arg(name).arg(kindWord).arg(countText)
                               : access.length > 0 ? qsTr("%1, %2, %3, %4").arg(name).arg(kindWord).arg(typeText).arg(accessWords)
                               : qsTr("%1, %2, %3").arg(name).arg(kindWord).arg(typeText)
    // What the columns say, for a reader that does not walk them.
    Accessible.description: container ? "" : facts.split(" · ")
        .concat(idText.length > 0 ? [qsTr("ID %1").arg(idText)] : [])
        .filter(part => part.length > 0).join(", ")

    // The fill and, over it, the indent guides every tree draws (NT-1), the
    // current branch's brighter.
    property BranchGuide guide: null
    background: TreeRowFill {
        row: row
        TreeGuides {
            anchors.fill: parent
            depth: row.depth
            origin: row.leftMargin
            step: row.indentation
            activeLevel: row.guide ? row.guide.level : -1
            inBranch: !!row.guide && row.guide.holds(row.row)
        }
    }

    contentItem: Item {
        id: content
        // The kind's glyph and the name, up to the first column's gap.
        RowLayout {
            width: Math.max(0, row.firstColumn - Type.columnGap - content.x)
            height: content.height
            spacing: Type.spacing
            KindIcon {
                objectName: "descriptorRowKind"
                kind: row.shownKind
                color: row.detailColor
                // A layout takes an icon's implicit 20 px, not its width.
                Layout.preferredWidth: Type.iconSize
                Layout.preferredHeight: Type.iconSize
            }
            Label {
                objectName: "descriptorRowName"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: row.name
                color: row.textColor
                font.weight: row.container ? Type.headingWeight : Font.Normal
            }
        }
        // A group's count starts where the first column does and may run over
        // the ones after it.
        Label {
            objectName: "descriptorRowCount"
            visible: row.container
            x: row.firstColumn - content.x
            width: Math.max(0, content.width - x)
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            font.pointSize: Type.caption
            color: row.highlighted ? Theme.selectedForeground : Theme.textMuted
            text: row.countText
        }
        // A named type in two tones, its scope muted, as the Device tree writes it.
        TypeLabel {
            objectName: "descriptorRowType"
            readonly property var place: row.cells.type
            visible: !!place && !row.container
            x: place ? place.x - content.x : 0
            width: place ? place.width : 0
            anchors.verticalCenter: parent.verticalCenter
            typeText: row.typeText
            nameColor: row.detailColor
            scopeColor: row.highlighted ? Theme.selectedForeground : Theme.textMuted
        }
        // The Field's access, letter by letter, a dash for what it lacks.
        Row {
            objectName: "descriptorRowAccess"
            readonly property var place: row.cells.access
            readonly property string text: row.mark
            visible: !!place && !row.container
            x: place ? place.x - content.x : 0
            width: place ? place.width : 0
            anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: row.mark.length
                Label {
                    required property int index
                    text: row.mark.charAt(index)
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    color: row.highlighted ? Theme.selectedForeground : text === "-" ? Theme.textDisabled : Theme.textSecondary
                }
            }
            HoverHandler { id: accessHover }
            PlainToolTip { visible: accessHover.hovered && row.accessWords.length > 0; text: row.accessWords; delay: 700 }
        }
        // The rest of what is declared: elided, the whole text on hover.
        Repeater {
            model: ["unit", "range", "step", "default", "id"]
            Label {
                id: cell
                required property string modelData
                readonly property var place: row.cells[modelData]
                objectName: "descriptorRow" + modelData.charAt(0).toUpperCase() + modelData.slice(1)
                visible: !!place && !row.container
                x: place ? place.x - content.x : 0
                width: place ? place.width : 0
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.family: Type.fixedFamily
                font.pointSize: Type.caption
                color: row.detailColor
                text: modelData === "unit" ? row.unit
                    : modelData === "step" ? row.step
                    : modelData === "default" ? row.defaultText
                    : modelData === "id" ? row.idText
                    : !row.unitJoined || row.unit.length === 0 ? row.range
                    : row.range.length > 0 ? row.range + " " + row.unit : row.unit
                HoverHandler { id: cellHover }
                PlainToolTip {
                    objectName: "descriptorCellTip"
                    visible: cellHover.hovered && cell.truncated
                    text: cell.text
                    width: Math.min(implicitWidth, Type.bodyPixels * 30)
                    delay: 700
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        radius: 3
        border.width: 2
        border.color: Theme.focusRing
        visible: row.treeView.activeFocus && row.current
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        // The index of this row now: a delegate is reused for other rows.
        onTapped: function(point) { row.contextMenuRequested(row.treeView.index(row.row, 0), point.position.x, point.position.y) }
    }
}
