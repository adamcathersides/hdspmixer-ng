// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// The mouse's part of a fader or pan: it moves with the pointer from wherever
// that was pressed. Movement is measured in the window, because the control
// itself may move or grow meanwhile.
MouseArea {
    id: root

    required property T.Control control // gets the focus
    property real value: 0 // 0..1, as it is without a drag
    property bool vertical: false // up is more; otherwise right is
    property real travel: 1 // pixels from 0 to 1
    property bool wheelAdjusts: true
    readonly property real shownValue: dragging ? Math.max(0, Math.min(1, wanted)) : value

    property bool dragging: false
    property bool reversed: false // to be set in onStarted
    property real wanted: 0 // may be past the ends: then the handle waits for the pointer
    property real last: 0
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
    function finish() {
        if (!dragging)
            return;
        dragging = false;
        finished();
    }
    function along(x: real, y: real): real {
        const p = mapToItem(null, x, y);
        return vertical ? -p.y : p.x;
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
        wanted = value;
        reversed = false;
        dragging = true;
        started(event.x, event.y);
    }
    onPositionChanged: event => {
        if (!dragging)
            return;
        const before = shownValue, now = along(event.x, event.y);
        const fine = event.modifiers & Qt.ShiftModifier ? 0.1 : 1;
        wanted += (now - last) / travel * fine * (reversed ? -1 : 1);
        last = now;
        if (shownValue !== before)
            moved(shownValue);
    }
    onReleased: finish()
    onCanceled: finish()
    onDoubleClicked: {
        if (!pressedBefore.twice)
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
        stepped(delta.y / 120 * (event.inverted ? -1 : 1), event.modifiers & Qt.ShiftModifier);
    }
}
