// A tree row's indent guides (NT-1): one 1 px line under each ancestor's
// chevron, the current branch's brighter - the one thing the cursor moves.
// Every tree draws them so: the Device tree, Details' trees and the
// Watchlist's Tree. Fill the row with it; the row says where its guides start
// (origin), how far apart they are (step), where a capped step leaves the
// deeper ones out (limit), and whether it lies in the current branch, whose
// guide is at activeLevel (TreeBranch.span()). MIT.
import QtQuick

Item {
    id: guides
    property int depth: 0
    property real origin: 0
    property real step: Type.indent
    // A guide right of this x is not drawn: past the cap of a narrowed step a
    // row's chevron stands left of its deeper guides.
    property real limit: Number.POSITIVE_INFINITY
    property int activeLevel: -1
    property bool inBranch: false

    Accessible.ignored: true

    Repeater {
        model: guides.depth
        Rectangle {
            required property int index
            objectName: "indentGuide"
            readonly property real lineX: Math.round(guides.origin + index * guides.step + Type.indent / 2)
            readonly property bool active: guides.inBranch && index === guides.activeLevel
            visible: lineX <= guides.limit + 0.5
            x: lineX
            width: 1
            height: guides.height
            color: active ? Theme.outline : Theme.outlineVariant
            Accessible.ignored: true
        }
    }
}
