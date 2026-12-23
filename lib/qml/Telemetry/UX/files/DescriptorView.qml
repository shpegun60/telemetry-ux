// The descriptor codec's view: which descriptor this is (its fingerprint, with
// Copy), how much it describes, and every endpoint as a tree in the Device
// tree's shape (DV-1) - groups at any depth, subgroups first, then a group's
// Fields, Commands and Services, a struct's members - each row with its kind's
// icon, its type (a named one in two tones) and its access; paths in the one
// grammar, "group/sub/Endpoint.member[2]". The tree opens
// folded, and a struct's members are made when it is opened, so a descriptor
// of megabytes opens at once. Find narrows the tree to the matches and their
// parents. Copy takes a node's path, its value line, or its whole subtree as
// indented text, JSON or TSV. MIT.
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

    // ---- the columns the user sizes (CO-1, CO-2) ----
    ColumnArrangement {
        id: columnLayout
        objectName: "descriptorColumnLayout"
        key: "viewer.descriptor"
        columns: [
            {id: "name", title: qsTr("Name"), kind: "name", anchor: "start"},
            {id: "type", title: qsTr("Type"), kind: "text"},
            {id: "access", title: qsTr("rw"), kind: "glyph"}
        ]
    }
    // The widths the user gave, in pixels at this zoom; a column never takes
    // more than 60 % of the view.
    readonly property var userWidths: {
        void columnLayout.revision
        const out = {}
        for (const id of ["type", "access"]) {
            const ems = columnLayout.widthEms(id)
            if (ems > 0)
                out[id] = Math.min(ems * Type.bodyPixels, width * 0.6)
        }
        return out
    }
    // The row family's widths (family_spec A3): Type as its words need, the
    // access two letters under "rw"; it gives way first when names run short.
    readonly property real typeLeast: Math.round(Type.bodyPixels * 6)
    readonly property real typeWidth: userWidths.type > 0 ? Math.max(Type.nameFloor, userWidths.type)
        : Math.min(Math.round(Type.bodyPixels * 13), Math.max(typeLeast, width * 0.3))
    readonly property real accessLeast: Math.ceil(accessMetrics.advanceWidth) + 2
    readonly property real accessWidth: Math.max(accessLeast, userWidths.access || 0)
    readonly property bool accessShown: width >= Type.bodyPixels * 24
    // The header's columns as the rows lay them out, from the right edge.
    function columnCells(width) {
        const right = width - Type.padding
        const accessX = right - accessWidth
        const typeX = (accessShown ? accessX - Type.padding : right) - typeWidth
        const out = [{id: "name", x: Type.padding, width: Math.max(0, typeX - 2 * Type.padding), title: qsTr("Name"),
                      movable: false, resizable: false, flex: true, min: Type.nameFloor},
                     {id: "type", x: typeX, width: typeWidth, title: qsTr("Type"), movable: false, resizable: true,
                      min: Type.nameFloor, max: view.width * 0.6}]
        if (accessShown)
            out.push({id: "access", x: accessX, width: accessWidth, title: qsTr("rw"), movable: false, resizable: true,
                      fixed: true, min: accessLeast, max: view.width * 0.6})
        return out
    }
    TextMetrics { id: accessMetrics; font.family: Type.fixedFamily; font.pointSize: Type.caption; text: "rw" }
    property alias findText: decodedTree.findText

    function focusContent() { decodedTree.focusContent() }
    function openFind() { decodedTree.openFind() }
    function current() { return decodedTree.current() }

    // A node's menu: its path and line, its subtree in three forms.
    RowMenu {
        id: nodeMenu
        objectName: "descriptorMenu"
        letters: true
        MenuItem {
            objectName: "descriptorCopyPath"
            text: qsTr("Copy &path\tAlt+Shift+C")
            enabled: decodedTree.hasCurrent
            onTriggered: decodedTree.copyPath()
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
            Layout.fillWidth: true
            Layout.leftMargin: Type.padding
            Layout.rightMargin: Type.padding
            spacing: Type.spacing
            Label {
                objectName: "descriptorSummary"
                // Its own width, never more; narrow, it gives way (elided)
                // before Copy does. The fingerprint takes what is left.
                elide: Text.ElideRight
                font.pointSize: Type.caption
                color: Theme.textSecondary
                text: view.decoded.summary
            }
            Label {
                text: view.decoded.summary.length > 0 ? qsTr("· fingerprint") : qsTr("Fingerprint")
                font.pointSize: Type.caption
                color: Theme.textSecondary
            }
            Label {
                objectName: "descriptorFingerprint"
                Layout.fillWidth: true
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
                readonly property var cells: view.columnCells(width)
                Label {
                    id: nameHeading
                    x: Type.padding
                    width: headings.cells[0].width
                    elide: Text.ElideRight
                    text: qsTr("Name")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
                Label {
                    objectName: "descriptorTypeHeading"
                    x: headings.cells[1].x
                    width: headings.cells[1].width
                    elide: Text.ElideRight
                    text: qsTr("Type")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
                Label {
                    objectName: "descriptorAccessHeading"
                    visible: view.accessShown
                    x: headings.cells.length > 2 ? headings.cells[2].x : 0
                    width: view.accessWidth
                    font.family: Type.fixedFamily
                    text: qsTr("rw")
                    Accessible.name: qsTr("Access")
                    font.pointSize: Type.caption
                    color: Theme.textSecondary
                }
                ColumnHeader {
                    objectName: "descriptorColumnHeader"
                    anchors.fill: parent
                    layout: columnLayout
                    cells: headings.cells
                    gap: Type.padding
                    fromRight: true
                    guideHeight: decodedTree.tree.height
                    onLeave: decodedTree.focusContent()
                }
            }

            delegate: DescriptorRow {
                guide: decodedTree.guide
                typeWidth: view.typeWidth
                accessWidth: view.accessWidth
                accessShown: view.accessShown
                onContextMenuRequested: function(index, x, y) { decodedTree.openMenu(index, this, x, y) }
            }
        }
    }
}
