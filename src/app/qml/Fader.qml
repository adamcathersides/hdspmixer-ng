// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// Moves with the pointer, from wherever that was pressed: pressing alone never
// changes the level.
T.Control {
    id: root

    property real position: 0 // 0..1
    property real defaultPosition: 0
    property real maxLevel: 2 // see Levels
    property color accent: Theme.ink
    property bool wheelAdjusts: true
    readonly property bool dragging: mouse.dragging
    readonly property real shownPosition: dragging ? Math.max(0, Math.min(1, mouse.wanted)) : position
    readonly property real travel: Math.max(1, height - cap.height)
    signal editStarted
    signal edited(real position)
    signal editFinished

    function cancel() {
        mouse.finish();
    }
    function step(db: real) {
        if (!dragging)
            edited(Levels.step(position, db, maxLevel));
    }

    focusPolicy: Qt.StrongFocus
    onEnabledChanged: if (!enabled) cancel()
    onVisibleChanged: if (!visible) cancel()

    // For screen readers, which look for these names.
    readonly property real value: shownPosition
    readonly property real minimumValue: 0
    readonly property real maximumValue: 1
    Accessible.role: Accessible.Slider
    Accessible.description: Levels.text(Levels.fromPosition(shownPosition, maxLevel))
    Accessible.onIncreaseAction: step(0.5)
    Accessible.onDecreaseAction: step(-0.5)

    Keys.onPressed: event => {
        const fine = event.modifiers & Qt.ShiftModifier;
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return;
        switch (event.key) {
        case Qt.Key_Up: step(fine ? 0.1 : 0.5); break;
        case Qt.Key_Down: step(fine ? -0.1 : -0.5); break;
        case Qt.Key_PageUp: step(3); break;
        case Qt.Key_PageDown: step(-3); break;
        case Qt.Key_Home: if (!dragging) edited(defaultPosition); break;
        default: return;
        }
        event.accepted = true;
    }

    // 0 dB
    Rectangle {
        x: Math.round((parent.width - width) / 2)
        y: Math.round((1 - root.defaultPosition) * root.travel + cap.height / 2)
        width: Math.min(parent.width - 4, cap.width)
        height: 1
        color: Theme.line
    }
    Rectangle {
        id: groove
        x: Math.round((parent.width - width) / 2)
        y: cap.height / 2 - 5
        width: 4
        height: cap.y - y + 2 // neither part goes on behind the cap, which would show in a dimmed one
        radius: 2
        color: Theme.well
        visible: height > 0
    }
    Rectangle {
        x: groove.x
        y: cap.y + cap.height - 2
        width: 4
        height: cap.height / 2 + root.travel + 5 - y
        radius: 2
        color: Qt.tint(Theme.well, Qt.alpha(root.accent, 0.75))
        visible: height > 0
    }
    // The cap's shadow
    Rectangle {
        x: cap.x - 1
        y: cap.y + 2
        width: cap.width + 2
        height: cap.height + 2
        radius: 4
        color: "#50000000"
    }
    Rectangle {
        id: cap
        objectName: "handle"
        x: Math.round((parent.width - width) / 2)
        y: (1 - root.shownPosition) * root.travel
        width: Math.min(parent.width, 46)
        height: 20
        radius: 3
        gradient: Gradient {
            GradientStop { position: 0; color: "#59616a" }
            GradientStop { position: 0.45; color: "#454c54" }
            GradientStop { position: 0.55; color: "#3a4047" }
            GradientStop { position: 1; color: "#4b525a" }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "white"
            opacity: root.dragging ? 0.12 : hover.hovered ? 0.06 : 0
        }
        Rectangle {
            x: 3
            y: 9
            width: parent.width - 6
            height: 2
            color: root.shownPosition > 0 ? root.accent : "#7b838b"
        }
    }

    HoverHandler { id: hover }

    MouseArea {
        id: mouse

        property bool dragging: false
        property real wanted: 0 // may be past the ends, so that the cap waits for the pointer
        property real lastY: 0

        function finish() {
            if (!dragging)
                return;
            dragging = false;
            root.editFinished();
        }

        anchors.fill: parent
        cursorShape: Qt.SizeVerCursor
        preventStealing: true
        onPressed: event => {
            root.forceActiveFocus(Qt.MouseFocusReason);
            root.focusReason = Qt.MouseFocusReason; // also if it had the focus
            lastY = event.y;
            wanted = root.position;
            dragging = true;
            root.editStarted();
        }
        onPositionChanged: event => {
            if (!dragging)
                return;
            const before = root.shownPosition;
            wanted -= (event.y - lastY) / root.travel * (event.modifiers & Qt.ShiftModifier ? 0.1 : 1);
            lastY = event.y;
            if (root.shownPosition !== before)
                root.edited(root.shownPosition);
        }
        onReleased: finish()
        onCanceled: finish()
        onDoubleClicked: {
            finish(); // so that a shaking hand does not move it off again
            root.edited(root.defaultPosition);
        }
        onWheel: event => {
            const delta = event.angleDelta;
            if (!root.wheelAdjusts || Math.abs(delta.y) <= Math.abs(delta.x)) {
                event.accepted = false;
                return;
            }
            const notches = delta.y / 120 * (event.inverted ? -1 : 1);
            root.step(notches * (event.modifiers & Qt.ShiftModifier ? 0.1 : 0.5));
        }
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus
    }
}
