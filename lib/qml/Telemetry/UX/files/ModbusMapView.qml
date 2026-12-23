// The Modbus map codec's view (MB-1c): the map's header in words, then one
// row per served value on the Viewer's table (TablePane) - its address in both
// numberings and its path stay at the left, then table, function codes, served
// type and scale, unit, range and note; the other columns are in the header's
// menu. A map made for another descriptor than the connected device's says so
// in the warning colour; one whose descriptor is not at hand shows its entries
// by their endpoint's ID and part. A Command's or a Service's parts (MB-1d)
// are rows of their own. Find, filter, sort, the funnel by table and access,
// selection and copies are the table's; Copy whole map gives every row and
// column in the map's own order. MIT.
//
// FileViewer loads it with `decoded`, a ModbusMapContent.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: view
    objectName: "modbusMapView"

    required property var decoded
    property var content: null

    // A host that shows the device's endpoints sets endpointsShown and answers
    // endpointRequested; endpointsAway says in words why it cannot be asked now.
    // place is "details" or "tree", with the endpoint's path, or "watchlist" or
    // "plot", with the row's own value path (a Field's rows only).
    property bool endpointsShown: false
    property string endpointsAway: ""
    signal endpointRequested(string path, string place)
    function focusContent() { pane.focusContent() }
    function openFind() { pane.openFind() }
    // Go to address (Ctrl+G), where there is a map to go in.
    readonly property bool goable: !decoded.absent
    function openGoTo() {
        if (!goable)
            return
        gotoBar.visible = true
        going.ask()
        Qt.callLater(function() {
            // Closed again meanwhile: a hidden field would keep the keyboard.
            if (!gotoBar.visible)
                return
            gotoField.forceActiveFocus()
            gotoField.selectAll()
        })
    }
    // Keys the table and the bar pass up.
    Keys.onShortcutOverride: function(event) { event.accepted = going.takes(event) }
    Keys.onPressed: function(event) {
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && event.modifiers === Qt.NoModifier
                && pane.view.activeFocus && going.request("details")) {
            event.accepted = true
            return
        }
        if (!going.takes(event))
            return
        if (event.key === Qt.Key_G)
            view.openGoTo()
        else
            going.copyPaths()
        event.accepted = true
    }
    // What the view does for itself: not a host's.
    QtObject {
        id: going
        objectName: "modbusMapState"
        property var found: ({})
        // The answer shown, and whether Enter has been pressed on this text.
        property int index: -1
        property bool hidden: false
        property string words: ""
        property bool bad: false
        function takes(event) {
            const only = event.modifiers === Qt.ControlModifier
            return (event.key === Qt.Key_G && only && view.goable)
                || (event.key === Qt.Key_C && event.modifiers === Qt.AltModifier + Qt.ShiftModifier
                    && view.decoded.pathColumn.length > 0)
        }
        function close() {
            gotoBar.visible = false
            pane.focusContent()
        }
        // While typing: what the text names, before Enter.
        function ask() {
            const at = pane.current()
            found = view.decoded.lookup(gotoField.text, at.valid ? view.decoded.table.sourceRow(at.row) : -1)
            index = -1
            hidden = false
            bad = false
            words = found.understood || found.none || ""
        }
        function show(row) {
            const at = view.decoded.table.rowOfSource(row)
            if (at >= 0)
                pane.showCell(at, 0)
        }
        function enter() {
            if (found.problem) {
                words = found.problem
                bad = true
                return
            }
            const answers = found.answers
            if (!answers)
                return
            if (answers.length === 0) {
                if (found.next >= 0)
                    show(found.next)
                return
            }
            const shown = answers.filter(function(a) { return view.decoded.table.rowOfSource(a.row) >= 0 })
            hidden = shown.length < answers.length
            if (shown.length === 0) {
                words = qsTr("%1 is hidden by the filter.").arg(answers[0].hex)
                return
            }
            if (answers.length === 1) {
                show(answers[0].row)
                going.close()
                return
            }
            index = (index + 1) % shown.length
            show(shown[index].row)
            words = qsTr("%1 of %2 · %3").arg(index + 1).arg(shown.length).arg(shown[index].words)
        }
        // The rows acted on: the selected ones, else the current cell's.
        function actedRows() {
            if (view.decoded.table.pickedCount > 0)
                return view.decoded.table.pickedRows()
            const at = pane.current()
            return at.valid ? [at.row] : []
        }
        function textOf(column) { return view.decoded.table.columnText(actedRows(), view.decoded.columns[column]) }
        function copyPaths() {
            const paths = view.decoded.table.columnText(actedRows(), view.decoded.pathColumn)
            if (paths.length > 0)
                Clipboard.setText(paths)
        }
        // Each numbering of the rows acted on, named by its value for one row.
        function addressItems() {
            const hex = textOf(0), modicon = textOf(1)
            const decimal = hex.split("\n").map(function(word) { return parseInt(word, 16) }).join("\n")
            const one = actedRows().length === 1
            return [{name: "modbusMapCopyHex", text: one ? hex : qsTr("Hex"), run: function() { Clipboard.setText(hex) }},
                    {name: "modbusMapCopyDecimal", text: one ? decimal : qsTr("Decimal"),
                     run: function() { Clipboard.setText(decimal) }},
                    {name: "modbusMapCopyModicon", text: one ? modicon : qsTr("Modicon"),
                     run: function() { Clipboard.setText(modicon) }}]
        }
        // The current row's names on the device, or none.
        function current() {
            const at = pane.current()
            return view.endpointsShown && at.valid
                   ? view.decoded.endpointOf(view.decoded.table.sourceRow(at.row)) : ({})
        }
        // Asks the host for the current row; false when there is nothing to ask.
        function request(place) {
            const names = current()
            const path = place === "details" || place === "tree" ? names.endpoint : names.value
            if (!path || view.endpointsAway.length > 0)
                return false
            view.endpointRequested(path, place)
            return true
        }
        function endpointEntries() {
            const names = current()
            if (!names.endpoint)
                return []
            const away = view.endpointsAway
            const entry = function(name, text, keys, place) {
                const words = away.length > 0 ? qsTr("%1 (%2)").arg(text).arg(away) : text
                return {section: "top", name: name, text: keys ? qsTr("%1\t%2").arg(words).arg(keys) : words,
                        able: away.length === 0, run: function() { going.request(place) }}
            }
            const out = [entry("modbusMapShowDetails", qsTr("Show de&tails"), "Enter", "details"),
                         entry("modbusMapShowInTree", qsTr("Show in the Device tr&ee"), "", "tree")]
            if (names.value) {
                out.push(entry("modbusMapWatch", qsTr("Add to &Watchlist"), "", "watchlist"))
                out.push(entry("modbusMapPlot", qsTr("Add to the &Plot"), "", "plot"))
            }
            out.push({section: "top", separator: true})
            return out
        }
        function menuEntries() {
            const any = actedRows().length > 0
            const out = endpointEntries()
            if (view.decoded.pathColumn.length > 0)
                out.push({section: "copy", name: "modbusMapCopyPath", text: qsTr("Copy &path\tAlt+Shift+C"), able: any,
                          run: copyPaths})
            if (any)
                out.push({section: "copy", name: "modbusMapCopyAddress", text: qsTr("Copy a&ddress"),
                          items: addressItems()})
            out.push({section: "find", name: "modbusMapGoToItem", text: qsTr("&Go to address…\tCtrl+G"),
                      run: view.openGoTo})
            return out
        }
        function cellTip(row, column) {
            const heading = view.decoded.table.heading(column)
            if (heading === view.decoded.pathColumn && heading.length > 0)
                return partWords(row)
            return heading === view.decoded.columns[0] || heading === view.decoded.columns[1]
                   ? view.decoded.addressWords(view.decoded.table.sourceRow(row)) : ""
        }
        // What the "#" part of a call's path is: whose it is, then the words of
        // the row's Note (MV-2). Nothing for a Field's row, which has no part.
        function partWords(row) {
            const names = view.decoded.endpointOf(view.decoded.table.sourceRow(row))
            if (!names.endpoint || names.value)
                return ""
            const text = function(heading) { return view.decoded.table.columnText([row], heading) }
            const part = text(view.decoded.pathColumn).slice(names.endpoint.length + 1)
            // Of a request or a response the member as the path has it, of a
            // status the number's or the code's name.
            const member = part.replace(/^[a-z]+\.?/, "")
            const whole = part.startsWith("request") ? qsTr("Request of %1")
                        : part.startsWith("call") ? qsTr("Call number of %1")
                        : part.startsWith("response") ? qsTr("Response of %1") : qsTr("Status of %1")
            const of = whole.arg(names.endpoint)
            const what = part.startsWith("status") ? text("Name") : member
            return qsTr("%1\n%2").arg(what.length > 0 ? qsTr("%1: %2").arg(of).arg(what) : of).arg(text("Note"))
        }
        readonly property string selectionWords: {
            const rows = view.decoded.table
            if (!rows)
                return ""
            void rows.pickedRevision
            return rows.pickedCount > 0 ? view.decoded.selectionWords() : ""
        }
    }

    // Characters each column is wide, by its title; others take 12.
    readonly property var characters: ({
        "Address": 8, "Modicon": 8, "Table": 16, "Function codes": 8, "Path": 34, "Name": 12, "Type": 12,
        "Served": 8, "Scale": 7, "Registers": 9, "Access": 14, "Unit": 6, "Range": 20, "Default": 12,
        "Origin": 10, "Note": 30, "Endpoint ID": 11, "Part": 22, "Byte": 6, "Decimal": 8
    })
    // The map's columns shown, in the user's order: indexes into its columns
    // and into every row of `decoded.rows`.
    readonly property var shownColumns: {
        const columns = view.decoded.columns
        const out = []
        // Decimal is the view's own column, not one of the map's.
        for (const column of pane.arranged) {
            const at = columns.indexOf(column.id)
            if (column.shown && at >= 0)
                out.push(at)
        }
        return out.length > 0 ? out : columns.map(function(title, i) { return i })
    }
    // Each of the map's columns: the user's width, else its characters.
    readonly property var widths: view.decoded.columns.map(function(title) {
        const column = pane.arranged.find(function(c) { return c.id === title })
        return column ? column.width : 0
    })
    readonly property real rowWidth: shownColumns.reduce(function(sum, column) { return sum + view.widths[column] }, 0)
    // The header's columns, left to right, as they stand now.
    readonly property var columnCells: pane.columnCells

    ColumnLayout {
        anchors.fill: parent
        spacing: Type.padding

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.padding
            Label {
                text: qsTr("Modbus map")
                color: Theme.textPrimary
                font.weight: Type.headingWeight
            }
            Label {
                id: summary
                objectName: "modbusMapSummary"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
                HoverHandler { id: summaryHover }
                ToolTip.visible: summaryHover.hovered && summary.truncated
                ToolTip.text: text
            }
            LinkButton {
                objectName: "modbusMapCopy"
                visible: !view.decoded.absent
                tint: Theme.textSecondary
                text: qsTr("Copy whole map")
                Accessible.name: qsTr("Copy the whole map as a table")
                onClicked: Clipboard.setText(view.decoded.text())
            }
        }

        // Made for another firmware's descriptor: its addresses are that
        // firmware's, so this comes first.
        Label {
            objectName: "modbusMapOtherDescriptor"
            visible: view.decoded.binding === "other" && !view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            color: Theme.warning
            text: qsTr("This map belongs to another firmware: it names descriptor %1, not the connected device's. "
                       + "A master reading the device connected now may find other values at these addresses.")
                  .arg(view.decoded.fingerprintGroups)
            Accessible.role: Accessible.AlertMessage
        }
        // An empty modbus.bin is no map, not a broken one (the SDK's ModbusMap.md): the
        // device's state, said in the ordinary secondary text, with no table.
        Label {
            objectName: "modbusMapAbsent"
            visible: view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            color: Theme.textSecondary
            text: qsTr("This device publishes no Modbus map")
            Accessible.role: Accessible.StaticText
        }
        Label {
            objectName: "modbusMapJoinProblem"
            visible: !view.decoded.joined && !view.decoded.absent
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            wrapMode: Text.Wrap
            font.pointSize: Type.caption
            color: Theme.textSecondary
            text: view.decoded.joinProblem
        }

        // Go to address (Ctrl+G): what the text names stands beside it as it
        // is typed; Enter goes there, and on to the next of several.
        GridLayout {
            id: gotoBar
            objectName: "modbusMapGotoBar"
            visible: false
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            columnSpacing: Type.padding
            rowSpacing: Type.tight
            readonly property bool narrow: view.width < 560 * Type.bodyPixels / 13
            columns: narrow ? 1 : 2
            RowLayout {
                Layout.fillWidth: !gotoBar.narrow ? false : true
                spacing: Type.padding
                Label {
                    visible: !gotoBar.narrow
                    text: qsTr("Go to address")
                    color: Theme.textSecondary
                }
                TextField {
                    id: gotoField
                    objectName: "modbusMapGotoField"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 220
                    font.family: Type.fixedFamily
                    placeholderText: qsTr("12, 0x0c, 40013 or h12")
                    Accessible.name: qsTr("Address to go to")
                    onTextChanged: if (gotoBar.visible) going.ask()
                    // Taken whole: the table gets the keyboard back and Enter means
                    // something else there.
                    Keys.onReturnPressed: going.enter()
                    Keys.onEnterPressed: going.enter()
                    Keys.onEscapePressed: going.close()
                }
                ToolButton {
                    objectName: "modbusMapGotoClose"
                    visible: gotoBar.narrow
                    flat: true
                    implicitWidth: Type.rowHeight
                    implicitHeight: Type.rowHeight
                    text: qsTr("×")
                    Accessible.name: qsTr("Close Go to address")
                    onClicked: going.close()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Type.padding
                Label {
                    id: gotoWords
                    objectName: "modbusMapGotoWords"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    color: going.bad ? Theme.error : Theme.textSecondary
                    font.pointSize: Type.caption
                    text: going.words
                    Accessible.role: going.bad ? Accessible.AlertMessage : Accessible.StaticText
                }
                LinkButton {
                    objectName: "modbusMapGotoClear"
                    visible: going.hidden
                    tint: Theme.textSecondary
                    font.pointSize: Type.caption
                    text: qsTr("Clear the filter")
                    onClicked: {
                        pane.clearFilter()
                        going.hidden = false
                        going.index = -1
                        going.enter()
                    }
                }
                ToolButton {
                    visible: !gotoBar.narrow
                    flat: true
                    implicitWidth: Type.rowHeight
                    implicitHeight: Type.rowHeight
                    text: qsTr("×")
                    Accessible.name: qsTr("Close Go to address")
                    onClicked: going.close()
                }
            }
        }

        QtObject {
            id: mapRows
            readonly property var rows: view.decoded.table
        }
        TablePane {
            id: pane
            objectName: "modbusMapTable"
            visible: !view.decoded.absent
            focus: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            content: mapRows
            stay: 2
            orderWord: qsTr("address order")
            arrangementKey: "viewer.modbus"
            hiddenAtFirst: view.decoded.hiddenColumns
            columnCharacters: view.characters
            shortTitles: ({"Function codes": qsTr("FC")})
            namePrefix: "modbusMap"
            pickedNote: going.selectionWords
            pickedNoteTip: qsTr("A read request asks one table for values next to each other: at most 125 registers "
                                + "or 2,000 bits, no value cut in two. A device refuses a read across an unused address.")
            cellTip: going.cellTip
            menuEntries: going.menuEntries
            Accessible.name: qsTr("Modbus map, %1").arg(view.decoded.summary)
        }
        // Without a table the words stand at the top.
        Item {
            visible: view.decoded.absent
            Layout.fillHeight: true
        }
    }
}
