// The descriptor codec's view: which descriptor this is (its fingerprint, with
// Copy), how much it describes, and every endpoint as a tree in the Device
// tree's shape (DV-1) - groups at any depth, subgroups first, then a group's
// Fields, Commands and Services, a struct's members - each row with its kind's
// icon and everything declared for it in columns (DV-2): type (a named one in
// two tones), access, unit, range, step, default and ID; a narrow view gives
// columns up one by one. Paths are in the one grammar,
// "group/sub/Endpoint.member[2]". A strip under the tree says all of the
// current row. The tree opens
// folded, and a struct's members are made when it is opened, so a descriptor
// of megabytes opens at once. Find narrows the tree to the matches and their
// parents. Copy takes a node's path, its ID, its value line, or its whole
// subtree as indented text, JSON or TSV. MIT.
//
// An index is taken from the selection when it is used, never kept: Find
// changes the shown rows under it.
//
// FileViewer loads it with `decoded`, a DescriptorContent.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

FocusScope {
    id: view
    objectName: "descriptorView"

    required property var decoded
    // The file it shows; a descriptor does not change, so it is not read again.
    property var content: null

    // ---- what a host that shows the device answers (DV-2) ----
    // Whether it takes what the row's menu asks of it; why it cannot now
    // ("not connected"), empty while it can.
    property bool endpointsShown: false
    property string endpointsAway: ""
    // place: "details", "tree", "watchlist" or "plot". For "details" and "tree"
    // path is the endpoint's (for "tree" also a group's); for "watchlist" and
    // "plot" the row's own, a member's included.
    signal endpointRequested(string path, string place)

    // ---- the columns the user sizes (CO-1, CO-2) ----
    ColumnArrangement {
        id: columnLayout
        objectName: "descriptorColumnLayout"
        key: "viewer.descriptor"
        columns: [
            {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
            {id: "type", title: qsTr("Type"), kind: "text", optional: true},
            {id: "access", title: qsTr("rw"), kind: "glyph", optional: true},
            {id: "unit", title: qsTr("Unit"), kind: "text", optional: true},
            {id: "range", title: qsTr("Range"), kind: "text", optional: true},
            {id: "step", title: qsTr("Step"), kind: "number", optional: true},
            {id: "default", title: qsTr("Default"), kind: "text", optional: true},
            {id: "id", title: qsTr("ID"), kind: "text", optional: true}
        ]
    }
    TextMetrics { id: accessMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "rw" }
    // Which columns there is room for and where each stands, from the view's
    // width and what the user changed.
    QtObject {
        id: sizes
        readonly property var ids: ["type", "access", "unit", "range", "step", "default", "id"]
        // Which column goes first while Name would be under 13 em.
        readonly property var givingWay: ["step", "id", "default", "unit", "access", "range"]
        readonly property real nameLeast: Math.round(Type.bodyPixels * 13)
        readonly property real accessLeast: Math.ceil(accessMetrics.advanceWidth) + 2
        function ems(count) { return Math.round(Type.bodyPixels * count) }
        // A column's width while nobody has sized it.
        function automatic(id) {
            switch (id) {
            case "type": return Math.min(ems(13), Math.max(ems(6), Math.round(view.width / 5)))
            case "access": return accessLeast
            case "unit": return ems(4)
            case "range": return ems(9)
            case "step": return ems(4)
            case "default": return ems(7)
            default: return ems(3.5)
            }
        }
        function least(id) { return id === "access" ? accessLeast : id === "range" || id === "type" ? Type.nameFloor : ems(2) }
        function left(shown, widths) {
            let width = view.width - 2 * Type.padding
            for (const id of shown)
                width -= widths[id] + Type.columnGap
            return width
        }
        readonly property var layout: {
            void columnLayout.revision
            const widths = {}
            for (const id of ids)
                widths[id] = automatic(id)
            // Those the user did not hide; then the ones there is no room
            // for go, those the user asked for after all the others.
            const shown = columnLayout.order.filter(id => id !== "name" && columnLayout.shownWhen(id, true))
            const order = givingWay.filter(id => columnLayout.visibility(id) === "auto")
                .concat(givingWay.filter(id => columnLayout.visibility(id) === "shown"))
            for (const id of order) {
                if (left(shown, widths) >= nameLeast)
                    break
                const at = shown.indexOf(id)
                if (at >= 0)
                    shown.splice(at, 1)
            }
            // A unit that went for room is read with the range.
            const unitJoined = shown.indexOf("unit") < 0 && shown.indexOf("range") >= 0
                               && columnLayout.shownWhen("unit", true)
            // What Name has beyond 26 em a long range or list gets, to 36 em.
            const spare = Math.max(0, Math.min(ems(27), left(shown, widths) - ems(26)))
            let grown = 0
            if (shown.indexOf("range") >= 0 && columnLayout.widthEms("range") <= 0)
                grown = spare
            widths.range += grown
            const sized = []
            for (const id of shown) {
                const own = columnLayout.widthEms(id)
                if (own > 0) {
                    widths[id] = Math.max(least(id), Math.min(own * Type.bodyPixels, view.width * 0.6))
                    sized.push(id)
                }
            }
            // Widths the user gave in a wider view leave Name its floor.
            let lacking = Type.nameFloor - left(shown, widths)
            if (lacking > 0) {
                const back = Math.min(grown, lacking)
                widths.range -= back
                lacking -= back
                let room = 0
                for (const id of sized)
                    room += widths[id] - least(id)
                const part = room > 0 ? Math.min(1, lacking / room) : 0
                for (const id of sized)
                    widths[id] -= (widths[id] - least(id)) * part
            }
            const at = {name: {x: Type.padding, width: Math.max(0, left(shown, widths))}}
            let x = at.name.x + at.name.width + Type.columnGap
            for (const id of shown) {
                at[id] = {x: x, width: widths[id]}
                x += widths[id] + Type.columnGap
            }
            return {shown: shown, at: at, unitJoined: unitJoined, typeWidth: widths.type, accessWidth: widths.access}
        }
        // The header's columns, as the rows lay them out.
        readonly property var cells: {
            const titles = {type: qsTr("Type"), access: qsTr("rw"), unit: qsTr("Unit"),
                            range: layout.unitJoined ? qsTr("Range, unit") : qsTr("Range"), step: qsTr("Step"),
                            default: qsTr("Default"), id: qsTr("ID")}
            const out = [{id: "name", x: layout.at.name.x, width: layout.at.name.width, title: qsTr("Name"),
                          movable: false, resizable: false, flex: true, min: Type.nameFloor}]
            for (const id of layout.shown)
                out.push({id: id, x: layout.at[id].x, width: layout.at[id].width, title: titles[id], movable: true,
                          resizable: true, fixed: id === "access", min: least(id), max: view.width * 0.6})
            return out
        }
        // What shows by the room alone, for the header's menu.
        readonly property var byRoom: {
            const out = {}
            for (const id of ids)
                out[id] = layout.shown.indexOf(id) >= 0
            return out
        }
        readonly property var titleOf: {
            const out = {}
            for (const cell of cells)
                out[cell.id] = cell
            return out
        }
    }
    readonly property real typeWidth: sizes.layout.typeWidth
    readonly property real accessWidth: sizes.layout.accessWidth
    readonly property bool accessShown: sizes.layout.shown.indexOf("access") >= 0

    // The words a row and its menu share.
    QtObject {
        id: rowWords
        function kind(kind, shownKind, name) {
            return kind === "group" ? qsTr("group")
                : kind === "request" || kind === "response" ? qsTr("part of a Service")
                : shownKind === "command" && kind === "endpoint" ? qsTr("Command")
                : shownKind === "service" && kind === "endpoint" ? qsTr("Service")
                : kind === "member" ? (name.startsWith("[") ? qsTr("element") : qsTr("member"))
                : qsTr("Field")
        }
        function access(mark) {
            return mark === "rw" ? qsTr("read and write") : mark === "r-" ? qsTr("read only")
                : mark === "-w" ? qsTr("write only") : mark === "--" ? qsTr("no access") : ""
        }
    }
    property alias findText: decodedTree.findText

    function focusContent() { decodedTree.focusContent() }
    function openFind() { decodedTree.openFind() }
    function current() { return decodedTree.current() }

    // The current row: read from the view when it changes, never kept.
    QtObject {
        id: currentRow
        readonly property var about: {
            void decodedTree.tree.rows
            return view.decoded.about(decodedTree.tree.selectionModel.currentIndex)
        }
    }

    // A node's menu: where the host shows it, its path, ID and line, its
    // subtree in three forms.
    RowMenu {
        id: nodeMenu
        objectName: "descriptorMenu"
        letters: true
        RowMenuItem {
            objectName: "descriptorShowDetails"
            offered: view.endpointsShown && currentRow.about.kind !== "group"
            able: view.endpointsAway.length === 0 && decodedTree.hasCurrent
            text: view.endpointsAway.length === 0 ? qsTr("Show &details")
                                                  : qsTr("Show &details (%1)").arg(view.endpointsAway)
            onTriggered: view.endpointRequested(currentRow.about.endpoint, "details")
        }
        RowMenuItem {
            objectName: "descriptorShowInTree"
            offered: view.endpointsShown
            able: view.endpointsAway.length === 0 && decodedTree.hasCurrent
            text: view.endpointsAway.length === 0 ? qsTr("Show in the Device &tree")
                                                  : qsTr("Show in the Device &tree (%1)").arg(view.endpointsAway)
            onTriggered: view.endpointRequested(currentRow.about.endpoint, "tree")
        }
        // The value right-clicked, of a Field that can be read; the Plot takes
        // one with a number in it.
        RowMenuItem {
            objectName: "descriptorAddToWatchlist"
            offered: view.endpointsShown && currentRow.about.watchable === true
            able: view.endpointsAway.length === 0
            text: view.endpointsAway.length === 0 ? qsTr("Add to &Watchlist")
                                                  : qsTr("Add to &Watchlist (%1)").arg(view.endpointsAway)
            onTriggered: view.endpointRequested(currentRow.about.path, "watchlist")
        }
        RowMenuItem {
            objectName: "descriptorAddToPlot"
            offered: view.endpointsShown && currentRow.about.plottable === true
            able: view.endpointsAway.length === 0
            text: view.endpointsAway.length === 0 ? qsTr("Add to the Pl&ot")
                                                  : qsTr("Add to the Pl&ot (%1)").arg(view.endpointsAway)
            onTriggered: view.endpointRequested(currentRow.about.path, "plot")
        }
        RowMenuSeparator {}
        MenuItem {
            objectName: "descriptorCopyPath"
            text: qsTr("Copy &path\tAlt+Shift+C")
            enabled: decodedTree.hasCurrent
            onTriggered: decodedTree.copyPath()
        }
        RowMenuItem {
            objectName: "descriptorCopyId"
            offered: currentRow.about.kind !== "group"
            able: (currentRow.about.idText || "").length > 0
            text: qsTr("Copy &ID")
            // As the Device tree copies it: with the descriptor it is for.
            onTriggered: Clipboard.setText(currentRow.about.idText + " " + currentRow.about.idWire + " descriptor "
                                           + view.decoded.fingerprint)
        }
        MenuItem {
            objectName: "descriptorCopyRow"
            text: qsTr("Copy &row")
            enabled: decodedTree.hasCurrent
            onTriggered: Clipboard.setText(view.decoded.rowOf(view.current()))
        }
        Menu {
            title: qsTr("Copy &as")
            MenuItem { text: qsTr("&Text"); onTriggered: decodedTree.copyAs("text", false) }
            MenuItem { text: qsTr("&JSON"); onTriggered: decodedTree.copyAs("json", false) }
            MenuItem { text: qsTr("T&SV"); onTriggered: decodedTree.copyAs("tsv", false) }
        }
        RowMenuSeparator {}
        Menu {
            title: decodedTree.findText.length > 0 ? qsTr("Copy shown a&s") : qsTr("Copy a&ll as")
            MenuItem { text: qsTr("&Text"); onTriggered: decodedTree.copyAs("text", true) }
            MenuItem { text: qsTr("&JSON"); onTriggered: decodedTree.copyAs("json", true) }
            MenuItem { text: qsTr("T&SV"); onTriggered: decodedTree.copyAs("tsv", true) }
        }
        onClosed: decodedTree.focusContent()
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: Type.tight

        // One caption line: what the descriptor declares, then its
        // fingerprint in groups of four, with Copy. The mode's segment above
        // already says Descriptor.
        RowLayout {
            id: summaryLine
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.spacing
            Label {
                objectName: "descriptorSummary"
                // Its own width, never more; narrow, it gives way (elided)
                // before Copy does. The fingerprint takes what is left.
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.maximumWidth: implicitWidth
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
            }
            Label {
                // The word goes before the digits or Copy would be cut.
                visible: view.width >= Type.bodyPixels * 28
                text: view.decoded.summary.length > 0 ? qsTr("· fingerprint") : qsTr("Fingerprint")
                font.pointSize: Type.caption
                color: Theme.textSecondary
            }
            Label {
                objectName: "descriptorFingerprint"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                font.family: Type.fixedFamily
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.fingerprintGroups
                HoverHandler { id: fingerprintHover }
                ToolTip.visible: fingerprintHover.hovered
                ToolTip.text: qsTr("A 64-bit number, stored little-endian at 0x0010")
            }
            LinkButton {
                objectName: "descriptorCopyFingerprint"
                tint: Theme.textSecondary
                text: qsTr("Copy")
                Accessible.name: qsTr("Copy the fingerprint")
                onClicked: Clipboard.setText(view.decoded.fingerprint)
            }
        }

        DecodedTreeView {
            id: decodedTree
            decoded: view.decoded
            prefix: "descriptor"
            model: view.decoded.endpoints
            findPlaceholder: qsTr("Find by name or path (Ctrl+F)")
            findName: qsTr("Find by name or path")
            menu: nodeMenu
            copyNoted: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            // Ctrl+C and Ctrl+Shift+C keep this view's own copy (a leaf its
            // line, a container its subtree).
            onCopyRequested: decodedTree.copyAs("text", false)
            onSubtreeCopyRequested: decodedTree.copyAs("text", false)

            // The columns' titles where the rows' cells stand, and over them
            // the gestures that size the columns.
            Item {
                id: headings
                objectName: "descriptorHeadings"
                Layout.fillWidth: true
                Layout.preferredHeight: nameHeading.implicitHeight
                Label {
                    id: nameHeading
                    objectName: "descriptorNameHeading"
                    x: Type.padding
                    width: sizes.layout.at.name.width
                    elide: Text.ElideRight
                    text: qsTr("Name")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
                Repeater {
                    model: sizes.ids
                    Label {
                        required property string modelData
                        readonly property var cell: sizes.titleOf[modelData]
                        objectName: "descriptor" + modelData.charAt(0).toUpperCase() + modelData.slice(1) + "Heading"
                        visible: !!cell
                        x: cell ? cell.x : 0
                        width: cell ? cell.width : 0
                        elide: Text.ElideRight
                        text: cell ? cell.title : ""
                        font.family: modelData === "access" ? Type.fixedFamily : Qt.application.font.family
                        font.pointSize: Type.caption
                        color: Theme.textSecondary
                        Accessible.name: modelData === "access" ? qsTr("Access") : text
                    }
                }
                ColumnHeader {
                    objectName: "descriptorColumnHeader"
                    anchors.fill: parent
                    layout: columnLayout
                    cells: sizes.cells
                    automatic: sizes.byRoom
                    fromRight: true
                    guideHeight: decodedTree.tree.height
                    onLeave: decodedTree.focusContent()
                }
            }

            delegate: DescriptorRow {
                guide: decodedTree.guide
                words: rowWords
                cells: sizes.layout.at
                unitJoined: sizes.layout.unitJoined
                onContextMenuRequested: function(index, x, y) { decodedTree.openMenu(index, this, x, y) }
            }
        }

        // The current row in full; it leaves a view too low for six rows.
        DescriptorStrip {
            Layout.fillWidth: true
            // From the view's height, not the tree's, which this changes.
            visible: view.height - summaryLine.height - decodedTree.tree.y - implicitHeight - 2 * Type.tight
                     >= 6 * Type.rowHeight
            about: currentRow.about
            words: rowWords
            onLeave: decodedTree.focusContent()
        }
    }
}
