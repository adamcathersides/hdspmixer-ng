// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// The mouse's part of a fader, a pan or a cell of the matrix: it moves with the
// pointer from wherever that was pressed. Movement is measured in the window, because the control
// itself may move or grow meanwhile.
MouseArea {
    id: root

    required property T.Control control // gets the focus
    property real value: 0 // 0..1, as it is without a drag
    property bool vertical: false // up is more; otherwise right is
    property real travel: 1 // pixels from 0 to 1
    // Pixels to go before a drag starts. Less than that, in any direction, is a tap.
    // At 0 every press starts a drag, and a double-click resets.
    property real threshold: 0
    property bool doubleClickResets: true // else its second press is like any other
    property bool wheelAdjusts: true
    readonly property real shownValue: dragging ? Math.max(0, Math.min(1, wanted)) : value

    readonly property real zoom: Window.window?.zoom ?? Theme.zoom // the mini window has its own
    property bool dragging: false
    property bool reversed: false // to be set in onStarted
    property real wanted: 0 // may be past the ends: then the handle waits for the pointer
    property real last: 0
    property bool waiting: false // pressed, and neither dragged nor let go
    property bool strayed: false // too far sideways for a tap
    property real across: 0 // where that was pressed, sideways
    readonly property bool busy: waiting || dragging
    signal touched(real x, real y) // pressed, before anything comes of it
    signal tapped(real x, real y)
    signal started(real x, real y)
    signal moved(real value)
    signal finished
    signal resetRequested
    signal stepped(real notches, bool fine)

    // Also forgets the first half of a double-click.
    function cancel() {
        pressedBefore.stop();
        finish();
    }
    function begin(x: real, y: real) {
        waiting = false;
        wanted = value;
        reversed = false;
        dragging = true;
        started(x, y);
    }
    function finish() {
        waiting = false;
        if (!dragging)
            return;
        dragging = false;
        finished();
    }
    function along(x: real, y: real): real {
        const p = mapToItem(null, x, y);
        return (vertical ? -p.y : p.x) / zoom;
    }
    function sideways(x: real, y: real): real {
        const p = mapToItem(null, x, y);
        return (vertical ? p.x : p.y) / zoom;
    }
    // How far a wheel was turned, up being more.
    function notches(event: WheelEvent): real {
        return event.angleDelta.y / 120 * (event.inverted ? -1 : 1);
    }

    // Whether the last press was here as well. If not, the second half of a
    // double-click on something that went away is just a press.
    Timer {
        id: pressedBefore
        property bool twice: false
        interval: Application.styleHints.mouseDoubleClickInterval
    }

    preventStealing: true
    onPressed: event => {
        control.forceActiveFocus(Qt.MouseFocusReason);
        control.focusReason = Qt.MouseFocusReason; // also if it had the focus
        pressedBefore.twice = pressedBefore.running;
        pressedBefore.restart();
        last = along(event.x, event.y);
        across = sideways(event.x, event.y);
        strayed = false;
        touched(event.x, event.y);
        if (threshold > 0)
            waiting = true;
        else
            begin(event.x, event.y);
    }
    onPositionChanged: event => {
        if (waiting) {
            strayed = strayed || Math.abs(sideways(event.x, event.y) - across) > threshold;
            const way = along(event.x, event.y) - last;
            if (Math.abs(way) <= threshold)
                return;
            last += Math.sign(way) * threshold; // so that it starts without a jump
            begin(event.x, event.y);
        }
        if (!dragging)
            return;
        const before = shownValue, now = along(event.x, event.y);
        const fine = event.modifiers & Qt.ShiftModifier ? 0.1 : 1;
        wanted += (now - last) / travel * fine * (reversed ? -1 : 1);
        last = now;
        if (shownValue !== before)
            moved(shownValue);
    }
    onReleased: event => {
        const tap = waiting && !strayed;
        finish();
        if (tap)
            tapped(event.x, event.y);
    }
    onCanceled: finish()
    onDoubleClicked: {
        if (threshold > 0 || !doubleClickResets || !pressedBefore.twice)
            return;
        finish(); // so that a shaking hand does not move it off again
        resetRequested();
    }
    onWheel: event => {
        const delta = event.angleDelta;
        if (!wheelAdjusts || Math.abs(delta.y) <= Math.abs(delta.x)) {
            event.accepted = false;
            return;
        }
        stepped(notches(event), event.modifiers & Qt.ShiftModifier);
    }
}
