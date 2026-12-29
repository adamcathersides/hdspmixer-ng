// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// The level of an output, from left to right: a fader for where there is no height. As
// there, pressing alone never changes the level.
T.Control {
    id: root

    property real position: 0 // 0..1
    property color accent: Theme.ink
    readonly property real maxLevel: 1 // see Levels
    readonly property bool dragging: mouse.dragging
    readonly property real shownPosition: mouse.shownValue
    readonly property int travel: Math.max(1, width - cap.width)
    signal editStarted
    signal edited(real position)
    signal editFinished

    function step(db: real) {
        if (visible && enabled && !dragging)
            edited(Levels.step(position, db, maxLevel));
    }

    implicitHeight: 22
    focusPolicy: Qt.StrongFocus
    onEnabledChanged: if (!enabled) mouse.cancel()
    onVisibleChanged: if (!visible) mouse.cancel()

    readonly property real value: shownPosition
    readonly property real minimumValue: 0
    readonly property real maximumValue: 1
    Accessible.role: Accessible.Slider
    Accessible.description: Levels.text(Levels.fromPosition(shownPosition, maxLevel))
    Accessible.onIncreaseAction: step(0.5)
    Accessible.onDecreaseAction: step(-0.5)

    Keys.onPressed: event => {
        const by = event.modifiers & Qt.ShiftModifier ? 0.1 : 0.5;
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return;
        switch (event.key) {
        case Qt.Key_Right:
        case Qt.Key_Up: step(by); break;
        case Qt.Key_Left:
        case Qt.Key_Down: step(-by); break;
        case Qt.Key_PageUp: step(3); break;
        case Qt.Key_PageDown: step(-3); break;
        default: return;
        }
        event.accepted = true;
    }

    Rectangle {
        y: Math.round((parent.height - height) / 2)
        width: parent.width
        height: 4
        radius: Theme.corner(2)
        color: Theme.groove
        Rectangle {
            width: cap.x
            height: parent.height
            radius: parent.radius
            color: Qt.tint(Theme.groove, Qt.alpha(root.accent, Math.max(Theme.grooveTint, 0.5)))
        }
    }
    Rectangle {
        id: cap
        objectName: "handle"
        x: Math.round(root.shownPosition * root.travel)
        width: 16
        height: parent.height
        radius: Theme.capRadius
        color: Theme.capAbove
        border.color: Theme.capLine
        border.width: Theme.capLine.a > 0 ? 1 : 0
        Rectangle {
            x: 7
            y: 3
            width: 2
            height: parent.height - 6
            color: root.shownPosition > 0 ? root.accent : Theme.capMark
        }
    }
    DragArea {
        id: mouse
        anchors.fill: parent
        cursorShape: Qt.SizeHorCursor
        control: root
        value: root.position
        travel: root.travel
        doubleClickResets: false // to 0 dB would be loud
        onStarted: root.editStarted()
        onMoved: value => root.edited(value)
        onFinished: root.editFinished()
        onStepped: (notches, fine) => root.step(notches * (fine ? 0.1 : 0.5))
    }
    FocusRing {
        accent: root.accent
        visible: root.visualFocus
    }
}
