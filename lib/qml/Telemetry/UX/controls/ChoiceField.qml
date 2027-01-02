// A field to type in, with the usual values in a list that ▾ or the Down key opens:
//
//   ChoiceField {
//       choices: [{ value: "COM3", detail: "STMicroelectronics STLink Virtual COM Port" },
//                 { value: "COM10", detail: "" }]
//       onPicked: value => ...
//       onTextEdited: ...
//   }
//
// Not an editable ComboBox: that one completes what is typed from its list, so COM1
// would become a COM10 that happens to be there, and 10000 baud 1000000. Here the text
// is what was typed. The field is a TextField with all that one has. May still change. MIT.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic

TextField {
    id: field
    // [{ value, detail, title, note, noteName }]: the text that a row puts in the field, its second
    // line ("" for none), what its first line says where that is not the text itself, and a word at
    // the end of that line, or on a line of its own where the two have no room beside each other.
    // noteName: the part of the note that is shortened where even that line is too short, a name as
    // a rule; the rest of it never is.
    property var choices: []
    // Said in the list when it is empty. "": an empty list is not offered.
    property string noChoices: ""
    // What the list is, for a screen reader: "Ports on this computer".
    property string listName: ""
    property real listWidth: field.width
    // Whether two texts are one value: the list opens at the row of what was typed.
    property var same: (one, other) => one.toUpperCase() === other.toUpperCase()
    readonly property alias listOpen: list.opened
    readonly property bool listOffered: choices.length > 0 || noChoices.length > 0
    // The list is about to be shown: the moment to look for what belongs in it.
    signal listOpening()
    // A row was chosen, and its value is in the field.
    signal picked(string value)

    function openList() {
        if (!field.listOffered)
            return
        field.forceActiveFocus()
        field.listOpening()
        list.open()
    }
    function pick(value) {
        list.close()
        field.text = value
        field.picked(value)
    }

    selectByMouse: true
    rightPadding: listOffered ? chevron.width + Type.tight : leftPadding
    Keys.onDownPressed: field.openList()
    // No Accessible.role: as a ComboBox the field would not say its text.
    onEnabledChanged: if (!enabled) list.close()

    Basic.AbstractButton {
        id: chevron
        objectName: field.objectName + "Choices" // untranslated: a name for the checks
        anchors.right: parent.right
        visible: field.listOffered
        height: parent.height
        width: Type.controlHeight
        // The field has the keyboard, and Down there opens the same list.
        focusPolicy: Qt.NoFocus
        text: field.listName
        onClicked: list.opened ? list.close() : field.openList()
        contentItem: Text {
            text: "▾"
            color: !chevron.enabled ? Theme.textMuted : chevron.hovered || list.opened ? Theme.textPrimary : Theme.textSecondary
            font.pointSize: Type.body
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Accessible.ignored: true
        }
    }

    Basic.Popup {
        id: list
        objectName: field.objectName + "List" // untranslated: a name for the checks
        y: field.height + 2
        width: field.listWidth
        margins: 0 // whole inside the window
        padding: Type.tight
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onOpened: rows.mark(field.text)
        background: Rectangle { color: Theme.surface; border.color: Theme.outline; radius: Type.radius }
        contentItem: ListView {
            id: rows
            objectName: field.objectName + "Rows" // untranslated: a name for the checks
            implicitHeight: count > 0 ? Math.min(contentHeight, Type.rowHeight * 10) : empty.implicitHeight
            focus: true
            clip: contentHeight > height
            model: field.choices
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            // The list may be made anew while it is open: the row stays, wherever its value
            // is now. The view itself goes to the first one then, before it says so.
            property var known: null
            property string marked: ""
            function mark(value) {
                const row = text => field.choices.findIndex(choice => field.same(choice.value, text))
                known = field.choices
                currentIndex = Math.max(0, row(value) >= 0 ? row(value) : row(field.text))
                marked = known[currentIndex]?.value ?? ""
            }
            onCurrentIndexChanged: if (known === field.choices) marked = known[currentIndex]?.value ?? ""
            onModelChanged: if (list.opened) mark(marked)
            // A key held down since before is not a choice.
            function chosen(event) {
                const row = field.choices[currentIndex]
                if (row !== undefined && !event.isAutoRepeat)
                    field.pick(row.value)
            }
            Keys.onReturnPressed: event => chosen(event)
            Keys.onEnterPressed: event => chosen(event)
            Keys.onTabPressed: list.close()
            delegate: Basic.ItemDelegate {
                id: row
                required property var modelData
                required property int index
                readonly property string title: row.modelData.title ?? row.modelData.value
                objectName: field.objectName + "Row_" + index // untranslated: a name for the checks
                width: ListView.view.width
                readonly property int lines: 1 + (row.modelData.detail.length > 0 ? 1 : 0) + (row.note.length > 0 && !row.noteBeside ? 1 : 0)
                implicitHeight: Type.rowHeight + (lines - 1) * (Type.rowHeight - Type.padding)
                verticalPadding: 0
                horizontalPadding: Type.padding
                highlighted: ListView.isCurrentItem
                focusPolicy: Qt.NoFocus
                readonly property string note: row.modelData.note ?? ""
                readonly property bool noteBeside: measure.advanceWidth(note) + 2 <= availableWidth - title.implicitWidth - Type.groupSpacing
                // The note as it stands there, its name shortened in the middle where the line is too short.
                readonly property string noteShown: {
                    const name = row.modelData.noteName ?? "", at = name.length > 0 ? note.indexOf(name) : -1
                    if (at < 0 || noteBeside || measure.advanceWidth(note) + 2 <= availableWidth)
                        return note
                    const before = note.slice(0, at), after = note.slice(at + name.length)
                    return before + measure.elidedText(name, Text.ElideMiddle, Math.max(0, availableWidth - measure.advanceWidth(before + after) - 2)) + after
                }
                FontMetrics { id: measure; font: aside.font }
                ToolTip.visible: hovered && (noteShown !== note || aside.truncated || title.truncated || detail.truncated)
                ToolTip.delay: 700
                ToolTip.text: [row.title, row.note, row.modelData.detail].filter(each => each.length > 0).join("\n")
                text: [row.title, row.note, row.modelData.detail].filter(each => each.length > 0).join(", ")
                onClicked: field.pick(row.modelData.value)
                background: Rectangle {
                    radius: Type.radius
                    color: row.highlighted ? Theme.stateSelected : row.down ? Theme.statePressed
                         : row.hovered ? Theme.stateHover : "transparent"
                }
                contentItem: Column {
                    topPadding: Math.max(0, (row.height - words.height - detail.height * detail.visible) / 2)
                    Item {
                        id: words
                        width: parent.width
                        height: title.implicitHeight + (aside.visible && !row.noteBeside ? aside.implicitHeight : 0)
                        Label {
                            id: title
                            width: Math.min(implicitWidth, parent.width)
                            text: row.title
                            color: row.highlighted ? Theme.selectedForeground : Theme.textPrimary
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Label {
                            id: aside
                            objectName: row.objectName + "Note" // untranslated: a name for the checks
                            x: row.noteBeside ? parent.width - width : 0
                            y: row.noteBeside ? title.baselineOffset - baselineOffset : title.implicitHeight
                            width: Math.min(implicitWidth, parent.width)
                            visible: row.note.length > 0
                            text: row.noteShown
                            color: row.highlighted ? Theme.selectedForeground : Theme.textSecondary
                            font.pointSize: Type.caption
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                    Label {
                        id: detail
                        visible: row.modelData.detail.length > 0
                        width: parent.width
                        text: row.modelData.detail
                        color: row.highlighted ? Theme.selectedForeground : Theme.textMuted
                        font.pointSize: Type.caption
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                }
            }
            Label {
                id: empty
                visible: rows.count === 0
                width: rows.width
                padding: Type.padding
                text: field.noChoices
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
        }
    }
}
