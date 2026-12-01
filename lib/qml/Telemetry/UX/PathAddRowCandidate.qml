// One row of a "+" row's list (WL-10b), the same anatomy in every target:
// | padding | glyph | tight | path label (fills) | gap | type | gap | rw | gap | note | padding |,
// one row tall. The glyph says the kind (KindIcon, never a colour); the path
// is the one path label - groups and separators muted, the leaf bright,
// whole segments dropping under "…" - a group's in the heading weight and
// without its "/"; the type in two tones (TypeLabel), a group by what it
// holds; rw for a value; a note ("watched", "in Batch", "on Plot" after the
// curve's own colour). The type and note columns are as wide as the widest
// seen, growing only. Room short, the note goes first, then rw, then the
// type's scopes, then path segments; last the type elides. A 1 px rule
// inside the top of the first row of each kind after the first: the kinds
// read as blocks with no heading rows. Read leaf first. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: candidate
    // The PathAddRow it belongs to.
    required property var row
    required property int index
    required property string kind
    required property int category
    required property string path
    required property string completion
    required property string typeText
    required property string access
    required property string note
    required property int colorIndex
    required property bool kindRunStart
    required property string spoken
    objectName: row.namePrefix + "Candidate"
    height: Type.rowHeight
    readonly property bool chosen: index === row.highlighted
    readonly property bool group: category === 0
    readonly property color quiet: chosen ? Theme.selectedForeground : Theme.textMuted
    readonly property bool swatched: colorIndex >= 0 && colorIndex < row.curveColors.length

    // What each part asks for, and what the room keeps of them.
    readonly property real gap: Type.columnGap
    readonly property real pathX: Type.padding + Type.iconSize + Type.tight
    readonly property real end: width - Type.padding
    readonly property real typeOwn: Math.ceil(group ? countMetrics.advanceWidth : typeMetrics.advanceWidth)
    readonly property real typeShort: Math.ceil(group ? countMetrics.advanceWidth : shortMetrics.advanceWidth)
    readonly property real typeFull: Math.max(row.typeColumn, typeOwn)
    readonly property real rwWidth: Math.ceil(rwMetrics.advanceWidth("rw"))
    readonly property real noteOwn: note.length > 0 ? Math.ceil(noteMetrics.advanceWidth) + (swatched ? 8 + Type.tight : 0) : 0
    readonly property real noteFull: Math.max(row.noteColumn, noteOwn)
    // The columns grow after the rows are laid out, never inside a binding.
    function growColumns() {
        if (typeOwn > row.typeColumn)
            row.typeColumn = typeOwn
        if (noteOwn > row.noteColumn)
            row.noteColumn = noteOwn
    }
    onTypeOwnChanged: Qt.callLater(growColumns)
    onNoteOwnChanged: Qt.callLater(growColumns)
    Component.onCompleted: Qt.callLater(growColumns)
    function need(withNote, withRw, typeWidth) {
        return pathX + pathLabel.implicitWidth + (typeWidth > 0 ? gap + typeWidth : 0)
             + (withRw ? gap + rwWidth : 0) + (withNote && noteFull > 0 ? gap + noteFull : 0)
    }
    // The order things give way: the note, rw, the type's scopes; then
    // path segments, the type keeping its own width; last the type elides.
    // The columns line up while the room holds them.
    readonly property bool showNote: noteFull > 0 && need(true, true, typeFull) <= end
    readonly property bool showRw: need(false, true, typeFull) <= end
    readonly property bool shortScopes: need(false, false, typeOwn) > end
    readonly property real typeWanted: shortScopes ? typeShort : need(false, false, typeFull) <= end ? typeFull : typeOwn
    // Laid out from the right: note, rw, type; the path label takes the rest.
    readonly property real noteX: end - (showNote ? noteFull : 0)
    readonly property real rwX: noteX - (showNote ? gap : 0) - (showRw ? rwWidth : 0)
    readonly property real typeWidth: Math.max(0, Math.min(typeWanted,
                                                           rwX - (showRw ? gap : 0) - gap - pathX - pathLabel.shortestWidth))
    readonly property real typeX: rwX - (showRw ? gap : 0) - typeWidth

    TextMetrics { id: typeMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: candidate.group ? "" : candidate.typeText }
    TextMetrics { id: shortMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: candidate.group ? "" : typeLabel.cut(candidate.typeText) }
    TextMetrics { id: countMetrics; font.pointSize: Type.caption; text: candidate.group ? candidate.typeText : "" }
    TextMetrics { id: noteMetrics; font.pointSize: Type.caption; text: candidate.note }
    FontMetrics { id: rwMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption }

    Rectangle {
        anchors.fill: parent
        color: candidate.chosen ? Theme.stateSelected : pick.hovered ? Theme.stateHover : "transparent"
    }
    // The kinds as blocks: a 1 px rule with no height of its own.
    Rectangle {
        objectName: candidate.row.namePrefix + "KindRule"
        visible: candidate.kindRunStart
        width: parent.width
        height: 1
        color: Theme.outlineVariant
    }
    HoverHandler { id: pick }
    TapHandler {
        // A click as Tab: the path written, its children listed; a double
        // click as Enter.
        onTapped: candidate.row.choose(candidate.index)
        onDoubleTapped: {
            candidate.row.highlighted = candidate.index
            candidate.row.pickedByKeys = true
            candidate.row.enter(false)
        }
    }
    KindIcon {
        x: Type.padding
        anchors.verticalCenter: parent.verticalCenter
        kind: candidate.kind
        color: candidate.chosen ? Theme.selectedForeground : Theme.textSecondary
    }
    PathLabel {
        id: pathLabel
        objectName: candidate.row.namePrefix + "CandidatePath"
        x: candidate.pathX
        anchors.verticalCenter: parent.verticalCenter
        height: parent.height
        width: Math.max(0, (candidate.typeWidth > 0 ? candidate.typeX - candidate.gap : candidate.rwX - (candidate.showRw ? candidate.gap : 0))
                        - candidate.pathX)
        path: candidate.path
        leafWeight: candidate.group ? Type.headingWeight : Font.Normal
        prefixColor: candidate.quiet
        leafColor: candidate.chosen ? Theme.selectedForeground : Theme.textPrimary
        toolTipEnabled: false
    }
    TypeLabel {
        id: typeLabel
        objectName: candidate.row.namePrefix + "CandidateType"
        visible: !candidate.group && candidate.typeWidth > 0
        x: candidate.typeX
        width: candidate.typeWidth
        anchors.verticalCenter: parent.verticalCenter
        typeText: candidate.group ? "" : candidate.typeText
        shortScopes: candidate.shortScopes
        scopeColor: candidate.quiet
        nameColor: candidate.chosen ? Theme.selectedForeground : Theme.textSecondary
    }
    // A group by what it holds: "23 Fields · 3 Commands".
    Label {
        objectName: candidate.row.namePrefix + "CandidateCounts"
        visible: candidate.group && candidate.typeWidth > 0
        x: candidate.typeX
        width: candidate.typeWidth
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: candidate.group ? candidate.typeText : ""
        elide: Text.ElideRight
        font.pointSize: Type.caption
        color: candidate.quiet
    }
    Label {
        objectName: candidate.row.namePrefix + "CandidateAccess"
        visible: candidate.showRw && candidate.access.length > 0
        x: candidate.rwX
        width: candidate.rwWidth
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: candidate.access
        font.family: Type.fixedFamily
        font.pointSize: Type.caption
        color: candidate.quiet
    }
    Row {
        visible: candidate.showNote && candidate.note.length > 0
        x: candidate.noteX
        anchors.verticalCenter: parent.verticalCenter
        spacing: Type.tight
        // The curve's own colour (the Plot): identity; the words stay in text ink.
        Rectangle {
            visible: candidate.swatched
            width: 8
            height: 8
            anchors.verticalCenter: parent.verticalCenter
            color: visible ? candidate.row.curveColors[candidate.colorIndex] : "transparent"
        }
        Label {
            objectName: candidate.row.namePrefix + "CandidateNote"
            textFormat: Text.PlainText
            text: candidate.note
            font.pointSize: Type.caption
            color: candidate.quiet
        }
    }
    Accessible.role: Accessible.ListItem
    Accessible.name: candidate.spoken
    Accessible.selected: candidate.chosen
}
