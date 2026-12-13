// One row of the Values tree, and of the JSON tree: the name, the value and
// the type in fixed columns; a group carries its Field count where a value
// would be. In the Values tree a row leads with its kind's icon and writes a
// named type in two tones, as the Device tree does (DV-1). A value that changed in the latest snapshot is marked with a
// 2 px line in the info colour and drawn in it - not a dot, which reads as the
// Watchlist's OK; a Field the device could not give says so. A long
// array opens as ranges of 256, "[0 … 255]", "[256 … 511]", … - as Eclipse
// shows one - and a range opens like any row. The current row is
// highlighted, and framed while the tree has the keyboard. MIT.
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
    objectName: "valuesRow"

    required property string name
    required property string kind
    required property string typeText
    required property string value
    required property bool unavailable
    required property bool changed
    required property int count
    required property bool numeric
    required property int changedFields
    // The Device tree's kind, for the icon - "group", "value", "struct",
    // "array"; kindShown keeps its slot, so a range's name lines up.
    property string shownKind: ""
    // VL-1: the file's descriptor's unit beside the value, its range line in
    // the tooltip, and a value past its range in the warning ink with its words.
    property string unit: ""
    property string limitsHint: ""
    property int beyond: 0
    property string beyondWords: ""
    property bool kindShown: false
    // The Field's access, letter by letter; empty on other rows.
    property string access: ""
    property real accessWidth: 0

    property real valueWidth: 200
    // The unit's slot at the Value column's right, the view's: the digits
    // right-aligned before it, one x for every unit (VL-3c U1).
    property real unitSlot: 0
    signal unitMeasured(real unitWidth)
    property real typeWidth: 140
    property bool typeShown: true
    // The view's columns (CO-1): where each starts and where the first does,
    // from the tree's left edge, and how wide they are together - so the
    // cells line up with the heading in the user's order at any indent.
    property var columnX: ({})
    property real groupLeft: 0
    property real groupWidth: 0
    // Without a view's columns (a row on its own), the default order -
    // Value, Type, rw - hung from the row's right edge as the view does it.
    function ownWidth(id) { return id === "value" ? 10 + valueWidth : id === "type" ? typeWidth : accessWidth }
    function ownGap(id, last) { return last ? 0 : id === "value" ? Type.padding * 2 + 8 : Type.padding }
    readonly property var ownPlace: {
        const order = ["value"].concat(typeShown ? ["type"] : []).concat(accessWidth > 0 ? ["access"] : [])
        let total = 0
        for (let i = 0; i < order.length; ++i)
            total += ownWidth(order[i]) + ownGap(order[i], i === order.length - 1)
        const out = {left: width - rightPadding - total, width: total, x: {}}
        let x = out.left
        for (let i = 0; i < order.length; ++i) {
            out.x[order[i]] = x
            x += ownWidth(order[i]) + ownGap(order[i], i === order.length - 1)
        }
        return out
    }
    readonly property bool viewPlaced: Object.keys(columnX).length > 0
    readonly property var placeX: viewPlaced ? columnX : ownPlace.x
    readonly property real placeLeft: viewPlaced ? groupLeft : ownPlace.left
    readonly property real placeWidth: viewPlaced ? groupWidth : ownPlace.width

    readonly property bool group: kind === "group"
    // A struct's or array's one-line summary while folded; open, its members say it.
    readonly property string fieldsText: count === 1 ? qsTr("1 Field") : qsTr("%L1 Fields").arg(count)
    // A folded group still says how many of its Fields the latest snapshot changed.
    readonly property string valueText: group ? (changedFields > 0 ? qsTr("%1 · %L2 changed").arg(fieldsText).arg(changedFields)
                                                                   : fieldsText)
                                      : hasChildren && expanded ? "" : value
    readonly property color textColor: highlighted ? Theme.selectedForeground : Theme.textPrimary
    readonly property color detailColor: highlighted ? Theme.selectedForeground : Theme.textSecondary
    readonly property color valueColor: highlighted ? Theme.selectedForeground
                                      : group ? (changedFields > 0 ? Theme.info : Theme.textMuted)
                                      : unavailable ? Theme.textMuted
                                      : changed ? Theme.info : Theme.textPrimary

    signal contextMenuRequested(var index, real x, real y)

    implicitWidth: treeView.width
    implicitHeight: Type.rowHeight
    // The base style pads the row by half of what its content's implicit height
    // leaves over, and these cells have none: every cell would hang half a row
    // too low. They fill the row and centre themselves in it.
    topPadding: 0
    rightPadding: Type.padding
    text: name
    highlighted: current

    Accessible.role: Accessible.TreeItem
    // The kind in words, as the glyph shows it (NT-1); a range of elements
    // has no glyph of its own.
    readonly property string kindWord: group ? qsTr("group")
        : kind === "field" ? qsTr("Field")
        : kind === "element" ? qsTr("element")
        : kind === "member" ? qsTr("member") : ""
    readonly property string spokenName: kindWord.length > 0 ? qsTr("%1, %2").arg(name).arg(kindWord) : name
    // The value spoken with its unit, and a reading past the device's range
    // with its words (VL-3a): "312.4 V, above the device's range, 0 to 300 V".
    readonly property string spokenValue: {
        const withUnit = unit.length > 0 ? qsTr("%1 %2").arg(value).arg(unit) : value
        if (beyond === 0 || beyondWords.length === 0)
            return withUnit
        return qsTr("%1, %2").arg(withUnit).arg(beyondWords.charAt(0).toLowerCase() + beyondWords.slice(1))
    }
    Accessible.name: kind === "range" ? qsTr("%1, %2").arg(name.replace("…", qsTr("to"))).arg(typeText)
                   : group ? qsTr("%1, %2").arg(spokenName).arg(valueText)
                   : unavailable ? qsTr("%1, unavailable, %2").arg(spokenName).arg(typeText)
                   : value.length === 0 ? qsTr("%1, %2").arg(spokenName).arg(typeText)
                   : changed ? qsTr("%1, %2, changed, %3").arg(spokenName).arg(spokenValue).arg(typeText)
                   : qsTr("%1, %2, %3").arg(spokenName).arg(spokenValue).arg(typeText)
    Accessible.description: limitsHint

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
        id: cells
        // The kind's glyph and the name, up to the first column's gap.
        RowLayout {
            width: Math.max(0, row.placeLeft - Type.padding - cells.x)
            height: cells.height
            spacing: Type.spacing
            KindIcon {
                objectName: "valuesRowKind"
                visible: row.kindShown
                kind: row.shownKind
                color: row.detailColor
                // A layout takes an icon's implicit 20 px, not its width.
                Layout.preferredWidth: Type.iconSize
                Layout.preferredHeight: Type.iconSize
            }
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: row.name
                color: row.textColor
                font.weight: row.group ? Type.headingWeight : Font.Normal
            }
        }
        // The value; a changed one is drawn in the info colour. A group's
        // count spans every column right of Name, to the row's right edge.
        Item {
            x: (row.group ? row.placeLeft : (row.placeX.value || 0)) - cells.x
            width: row.group ? row.placeWidth : 10 + row.valueWidth
            height: cells.height
            // A reading past the device's range: the warning glyph at the
            // Value column's left edge, which no reading moves (VL-3a O);
            // the ink and the words say it too.
            ErrorGlyph {
                objectName: "valuesRowBeyond"
                visible: row.beyond !== 0 && !row.group
                x: 0
                width: 10
                height: 10
                anchors.verticalCenter: parent.verticalCenter
                color: row.highlighted ? Theme.selectedForeground : Theme.warning
            }
            Label {
                id: valueLabel
                objectName: "valuesRowValue"
                x: 10
                width: parent.width - 10 - (row.group ? 0 : row.unitSlot)
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                font.family: row.group ? Qt.application.font.family : Type.fixedFamily
                font.pointSize: row.group ? Type.caption : Type.body
                font.italic: row.unavailable
                horizontalAlignment: row.group || row.numeric ? Text.AlignRight : Text.AlignLeft
                color: row.beyond !== 0 && !row.highlighted && !row.group ? Theme.warning : row.valueColor
                text: row.valueText
                HoverHandler { id: valueHover }
                ToolTip.visible: valueHover.hovered && ToolTip.text.length > 0
                ToolTip.text: [truncated ? (row.unit.length > 0 && !row.group ? text + " " + row.unit : text) : "",
                               row.beyond !== 0 ? row.beyondWords : "", row.limitsHint]
                    .filter(function(part) { return part.length > 0 }).join("
")
            }
            // The unit in its slot, beside a number only (VL-3c U1, U2).
            Text {
                objectName: "valuesRowUnit"
                visible: !row.group && row.numeric && row.unit.length > 0 && row.valueText.length > 0
                         && row.unitSlot > 0
                x: valueLabel.x + valueLabel.width + Type.groupSpacing
                width: Math.max(0, row.unitSlot - Type.groupSpacing)
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: row.unit
                font.family: Type.fixedFamily
                color: row.highlighted ? Theme.selectedForeground : Theme.textSecondary
                Accessible.ignored: true
            }
            TextMetrics {
                font.family: Type.fixedFamily
                text: row.unit
                onAdvanceWidthChanged: if (row.unit.length > 0) row.unitMeasured(advanceWidth)
                Component.onCompleted: if (row.unit.length > 0) row.unitMeasured(advanceWidth)
            }
        }
        // A named type in two tones, its scope muted, as the Device tree writes it.
        TypeLabel {
            objectName: "valuesRowType"
            visible: row.typeShown && !row.group
            x: (row.placeX.type || 0) - cells.x
            width: row.typeWidth
            anchors.verticalCenter: parent.verticalCenter
            typeText: row.typeText
            nameColor: row.detailColor
            scopeColor: row.highlighted ? Theme.selectedForeground : Theme.textMuted
            HoverHandler { id: typeHover }
            ToolTip.visible: typeHover.hovered && truncated
            ToolTip.text: row.typeText
        }
        Row {
            objectName: "valuesRowAccess"
            visible: row.accessWidth > 0 && !row.group
            x: (row.placeX.access || 0) - cells.x
            width: row.accessWidth
            anchors.verticalCenter: parent.verticalCenter
            readonly property string text: row.access
            Repeater {
                model: row.access.length
                Label {
                    required property int index
                    text: row.access.charAt(index)
                    font.family: Type.fixedFamily
                    font.pointSize: Type.caption
                    color: row.highlighted ? Theme.selectedForeground : text === "-" ? Theme.textDisabled : Theme.textSecondary
                }
            }
        }
    }

    // A changed Field's mark: a line the row's height along its left edge,
    // not before the digits, where it read as a text cursor.
    Rectangle {
        objectName: "valuesChangeMark"
        x: 0
        width: 2
        height: row.height
        color: Theme.info
        visible: !row.group && row.changed && !row.highlighted
        Accessible.ignored: true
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
