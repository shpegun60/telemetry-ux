// The ghost of a refused drop (DD-1): a platform drag's cursor picture is
// still, so the return is drawn in our own windows with a copy of the
// badge. In the window the drag started from, the source draws it travelling
// back to the source row (travel); elsewhere, or with the source row out of
// view, the target draws it shrinking away where it was released (vanish).
// Each ghost is made in the window's content item, on top, and goes when its
// animation ends; with reduced motion none is drawn - the refusal stays on
// the target's notice line in words. Render-thread animators only. MIT.
pragma Singleton
import QtQuick

QtObject {
    id: ghosts
    // How many ghosts were drawn (for checks: none with reduced motion).
    property int made: 0
    readonly property Component ghost: Component {
        Image {
            id: shown
            objectName: "dropGhost"
            property real toX: 0
            property real toY: 0
            property var done: null
            z: 1000000
            fillMode: Image.Stretch
            sourceSize.width: Math.max(1, Math.ceil(width * 2))
            sourceSize.height: Math.max(1, Math.ceil(height * 2))
            cache: false
            smooth: true
            Accessible.ignored: true
            function finish() {
                if (typeof done === "function")
                    done()
                destroy()
            }
            ParallelAnimation {
                id: vanish
                ScaleAnimator { target: shown; from: 1; to: 0.92; duration: Motion.vanish; easing.type: Easing.InCubic }
                OpacityAnimator { target: shown; from: 1; to: 0; duration: Motion.vanish; easing.type: Easing.InCubic }
                onFinished: shown.finish()
            }
            ParallelAnimation {
                id: travel
                XAnimator { target: shown; to: shown.toX; duration: Motion.travel; easing.type: Easing.OutBack; easing.overshoot: 1.2 }
                YAnimator { target: shown; to: shown.toY; duration: Motion.travel; easing.type: Easing.OutBack; easing.overshoot: 1.2 }
                OpacityAnimator { target: shown; from: 1; to: 0.6; duration: Motion.travel; easing.type: Easing.OutCubic }
                onFinished: shown.finish()
            }
            function vanishNow() { vanish.start() }
            function travelNow() { travel.start() }
        }
    }
    // The badge a drag carried, as its payload names it: {url, width, height}.
    function badgeOf(payload) {
        const badge = payload && payload.badge ? payload.badge : null
        return badge && typeof badge.url === "string" && badge.url.length > 0 && badge.width > 0 && badge.height > 0
            ? badge : null
    }
    // The ghost shrinking away at (x, y) in root.
    function vanishAt(root, x, y, badge) {
        if (!root || !badge)
            return null
        const made = ghost.createObject(root, { source: badge.url, x: x, y: y, width: badge.width, height: badge.height })
        if (made) {
            ++ghosts.made
            made.vanishNow()
        }
        return made
    }
    // The ghost travelling from (fromX, fromY) to (toX, toY) in root; done() after.
    function travelTo(root, fromX, fromY, toX, toY, badge, done) {
        if (!root || !badge) {
            if (typeof done === "function")
                done()
            return null
        }
        const made = ghost.createObject(root, { source: badge.url, x: fromX, y: fromY, width: badge.width,
                                                height: badge.height, toX: toX, toY: toY, done: done })
        if (made) {
            ++ghosts.made
            made.travelNow()
        } else if (typeof done === "function")
            done()
        return made
    }
    // A target refused a drop at (x, y) in target, in window: noted for the
    // source; when the drag came from another window (or from none of ours),
    // the ghost vanishes here.
    function refused(target, window, x, y, payload, reduced) {
        if (!target || !window)
            return
        const fromSource = Motion.dragWindow === window
        Motion.noteRefusal(target.mapToGlobal(x, y), window)
        if (fromSource || reduced)
            return
        const badge = badgeOf(payload)
        const root = window.contentItem
        if (!badge || !root)
            return
        const at = target.mapToItem(root, x, y)
        vanishAt(root, at.x, at.y, badge)
    }
}
