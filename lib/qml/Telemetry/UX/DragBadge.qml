// What rides on the cursor while rows of the Device tree are dragged (the
// designer's section 16.3): the first row's glyph and path label, at most
// 240 px, then its count words, a Field's type, or "and 3 more". A group's
// counts are by kind (DD-2): "23 Fields" quiet, then the parts that act -
// "→ 3 Commands", "⇄ 1 Service" - in the primary text with their glyphs, so
// what a Batch would run stands out before the drop, never by colour alone.
// A platform drag cannot redraw it, so it is made once, at the press, as an
// image (Drag.imageSource); the target says the outcome in its own unit.
// The surface, a 1 px outline and the caption type. MIT.
import QtQuick
import QtQuick.Controls
import QtCore
import "DragSlots.js" as DragSlots

Rectangle {
    id: badge
    objectName: "dragBadge"
    // The first picked row: its kind (KindIcon's) and path.
    property string kind: ""
    property string path: ""
    // Under the path: "adc::Config", "and 3 more"; a group's counts instead,
    // {fields, commands, services}, when given.
    property string detail: ""
    property var counts: null
    readonly property bool counted: !!counts && ((counts.fields || 0) + (counts.commands || 0) + (counts.services || 0)) > 0
    // The image grabbed last, for Drag.imageSource; empty until made.
    property url image: ""
    readonly property real most: 240
    signal made(url image)

    // The grab written to one of a few rotating temp files (a name is never
    // reused while the last drag may still hold it); "" when it cannot be.
    // The rotation is the process's, shared by every badge, and the names carry a token
    // per process: at most eight files a run leave in the temp folder.
    function saved(result) {
        const dir = StandardPaths.writableLocation(StandardPaths.TempLocation).toString()
        const name = dir + "/telemetry-ux-drag-" + DragSlots.next() + ".png"
        // The url's path: "/tmp/…" on Linux and macOS, "C:/…" on Windows
        // (its "/C:/…" without the first slash).
        let file = decodeURIComponent(name.replace(/^file:\/\//, ""))
        if (/^\/[A-Za-z]:\//.test(file))
            file = file.slice(1)
        return result.saveToFile(file) ? name : ""
    }
    // Grabs what it shows now; made() carries the image's url.
    function make(kind, path, detail) {
        makeCounted(kind, path, detail, null)
    }
    // The same, a group's counts by kind under the path (DD-2).
    function makeCounted(kind, path, detail, counts) {
        badge.kind = kind
        badge.path = path
        badge.detail = detail
        badge.counts = counts || null
        badge.grabToImage(function(result) {
            // A file, not the grab's own image:// url: the platform drag asks
            // its image for a source size, which a grab result answers with
            // a warning on every request.
            const url = badge.saved(result) || result.url
            badge.image = url
            badge.made(url)
        })
    }

    width: Math.min(most, Math.ceil(Math.max(Type.iconSize + Type.spacing + pathLabel.implicitWidth,
                                               badge.counted ? countRow.implicitWidth : detailText.implicitWidth)) + Type.padding * 2)
    height: column.implicitHeight + Type.tight * 2
    color: Theme.surface
    border.width: 1
    border.color: Theme.outline
    radius: Type.radius
    Accessible.ignored: true
    Column {
        id: column
        x: Type.padding
        y: Type.tight
        width: badge.width - Type.padding * 2
        spacing: 0
        Row {
            spacing: Type.spacing
            width: parent.width
            KindIcon {
                anchors.verticalCenter: parent.verticalCenter
                kind: badge.kind
                color: Theme.textSecondary
            }
            PathLabel {
                id: pathLabel
                objectName: "dragBadgePath"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - Type.iconSize - Type.spacing
                path: badge.path
                toolTipEnabled: false
                font.pointSize: Type.caption
            }
        }
        // "23 Fields · → 3 Commands · ⇄ 1 Service": what acts in the primary text.
        Flow {
            id: countRow
            objectName: "dragBadgeCounts"
            visible: badge.counted
            width: parent.width
            spacing: Type.tight
            readonly property int fields: badge.counts ? badge.counts.fields || 0 : 0
            readonly property int commands: badge.counts ? badge.counts.commands || 0 : 0
            readonly property int services: badge.counts ? badge.counts.services || 0 : 0
            Label {
                objectName: "dragBadgeFields"
                visible: countRow.fields > 0
                text: countRow.fields === 1 ? qsTr("1 Field") : qsTr("%L1 Fields").arg(countRow.fields)
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
            Label {
                visible: countRow.fields > 0 && countRow.commands + countRow.services > 0
                text: "·"
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
            Row {
                visible: countRow.commands > 0
                spacing: 2
                KindIcon { kind: "command"; color: Theme.textPrimary; anchors.verticalCenter: parent.verticalCenter }
                Label {
                    objectName: "dragBadgeCommands"
                    text: countRow.commands === 1 ? qsTr("1 Command") : qsTr("%L1 Commands").arg(countRow.commands)
                    font.pointSize: Type.caption
                    color: Theme.textPrimary
                }
            }
            Label {
                visible: countRow.commands > 0 && countRow.services > 0
                text: "·"
                font.pointSize: Type.caption
                color: Theme.textMuted
            }
            Row {
                visible: countRow.services > 0
                spacing: 2
                KindIcon { kind: "service"; color: Theme.textPrimary; anchors.verticalCenter: parent.verticalCenter }
                Label {
                    objectName: "dragBadgeServices"
                    text: countRow.services === 1 ? qsTr("1 Service") : qsTr("%L1 Services").arg(countRow.services)
                    font.pointSize: Type.caption
                    color: Theme.textPrimary
                }
            }
        }
        Label {
            id: detailText
            objectName: "dragBadgeDetail"
            width: parent.width
            visible: text.length > 0 && !badge.counted
            text: badge.detail
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pointSize: Type.caption
            color: Theme.textMuted
        }
    }
}
