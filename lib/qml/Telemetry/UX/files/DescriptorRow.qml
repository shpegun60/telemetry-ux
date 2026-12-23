// One row of the Descriptor tree, as the Device tree draws it (DV-1): its kind's
// icon, the name, its type - a named one in two tones - and its access in fixed
// columns; a group carries its count where access would be. The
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

    property real typeWidth: 160
    property real accessWidth: 120
    property bool accessShown: true
    readonly property bool container: kind === "group"
    readonly property color textColor: highlighted ? Theme.selectedForeground : Theme.textPrimary
    readonly property color detailColor: highlighted ? Theme.selectedForeground : Theme.textSecondary
    readonly property string mark: accessMark
    readonly property string accessWords: mark === "rw" ? qsTr("read and write") : mark === "r-" ? qsTr("read only")
                                        : mark === "-w" ? qsTr("write only") : mark === "--" ? qsTr("no access") : ""

    signal contextMenuRequested(var index, real x, real y)

    implicitWidth: treeView.width
    implicitHeight: Type.rowHeight
    rightPadding: Type.padding
    text: name
    highlighted: current

    // The kind in words, as the glyph shows it (NT-1).
    readonly property string kindWord: container ? qsTr("group")
        : shownKind === "command" ? qsTr("Command")
        : shownKind === "service" ? qsTr("Service")
        : kind === "member" ? (name.startsWith("[") ? qsTr("element") : qsTr("member"))
        : qsTr("Field")
    Accessible.name: container ? qsTr("%1, %2, %3").arg(name).arg(kindWord).arg(countText)
                               : access.length > 0 ? qsTr("%1, %2, %3, %4").arg(name).arg(kindWord).arg(typeText).arg(accessWords)
                               : qsTr("%1, %2, %3").arg(name).arg(kindWord).arg(typeText)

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

    contentItem: RowLayout {
        spacing: Type.padding
        KindIcon {
            objectName: "descriptorRowKind"
            kind: row.shownKind
            color: row.detailColor
            // A layout takes an icon's implicit 20 px, not its width.
            Layout.preferredWidth: Type.iconSize
            Layout.preferredHeight: Type.iconSize
            // The name follows at the trees' gap, not the columns'.
            Layout.rightMargin: Type.spacing - parent.spacing
        }
        Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            elide: Text.ElideRight
            text: row.name
            color: row.textColor
            font.weight: row.container ? Type.headingWeight : Font.Normal
        }
        // A container's count stands at the right edge, over the columns it spans.
        Label {
            objectName: "descriptorRowCount"
            visible: row.container
            font.pointSize: Type.caption
            color: row.highlighted ? Theme.selectedForeground : Theme.textMuted
            text: row.countText
        }
        // A named type in two tones, its scope muted, as the Device tree writes it.
        TypeLabel {
            objectName: "descriptorRowType"
            visible: !row.container
            Layout.preferredWidth: row.typeWidth
            typeText: row.typeText
            nameColor: row.detailColor
            scopeColor: row.highlighted ? Theme.selectedForeground : Theme.textMuted
        }
        // The Field's access, letter by letter, a dash for what it lacks.
        Row {
            objectName: "descriptorRowAccess"
            visible: row.accessShown && !row.container
            Layout.preferredWidth: row.accessWidth
            readonly property string text: row.mark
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
