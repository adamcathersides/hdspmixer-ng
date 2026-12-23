// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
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
    readonly property real shownPosition: mouse.shownValue
    readonly property real travel: Math.max(1, height - cap.height)
    signal editStarted
    signal edited(real position)
    signal editFinished

    function cancel() {
        mouse.cancel();
    }
    function step(db: real) {
        if (visible && enabled && !dragging) // nobody sees what a hidden one does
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
        case Qt.Key_Home: if (visible && !dragging) edited(defaultPosition); break;
        default: return;
        }
        event.accepted = true;
    }

    Loader {
        anchors.fill: parent
        active: Theme.ticks.a > 0
        sourceComponent: Item {
            Repeater {
                model: [6, 3, -3, -6, -10, -15, -20, -30, -40, -60]
                Rectangle {
                    required property real modelData // dB
                    readonly property real level: Math.pow(10, modelData / 20)
                    x: Math.round((root.width - width) / 2)
                    y: Math.round((1 - Levels.toPosition(level, root.maxLevel)) * root.travel + cap.height / 2)
                    width: Math.min(root.width - 4, 24)
                    height: 1
                    color: Theme.ticks
                    visible: level <= root.maxLevel
                }
            }
        }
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
        width: Theme.grooveWidth
        height: cap.y - y + 2 // neither part goes on behind the cap, which would show in a dimmed one
        radius: width / 2
        color: Theme.well
        visible: height > 0
    }
    Rectangle {
        x: groove.x
        y: cap.y + cap.height - 2
        width: Theme.grooveWidth
        height: cap.height / 2 + root.travel + 5 - y
        radius: width / 2
        color: Qt.tint(Theme.well, Qt.alpha(root.accent, Theme.grooveTint))
        visible: height > 0
    }
    // The cap's shadow
    Rectangle {
        x: cap.x - 1
        y: cap.y + 2
        width: cap.width + 2
        height: cap.height + 2
        radius: Theme.capRadius + 1
        color: Theme.shadow
    }
    Rectangle {
        id: cap
        objectName: "handle"
        x: Math.round((parent.width - width) / 2)
        y: (1 - root.shownPosition) * root.travel
        width: Math.min(parent.width, 46)
        height: 20
        radius: Theme.capRadius
        border.color: Theme.capLine
        border.width: Theme.capLine.a > 0 ? 1 : 0
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.capTop }
            GradientStop { position: 0.45; color: Theme.capAbove }
            GradientStop { position: 0.55; color: Theme.capBelow }
            GradientStop { position: 1; color: Theme.capBottom }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.capHover
            opacity: root.dragging ? 0.12 : hover.hovered ? 0.06 : 0
        }
        Rectangle {
            x: 3
            y: 9
            width: parent.width - 6
            height: 2
            color: root.shownPosition > 0 ? root.accent : Theme.capMark
        }
    }

    HoverHandler { id: hover }

    DragArea {
        id: mouse
        anchors.fill: parent
        cursorShape: Qt.SizeVerCursor
        control: root
        vertical: true
        value: root.position
        travel: root.travel
        wheelAdjusts: root.wheelAdjusts
        onStarted: root.editStarted()
        onMoved: value => root.edited(value)
        onFinished: root.editFinished()
        onResetRequested: root.edited(root.defaultPosition)
        onStepped: (notches, fine) => root.step(notches * (fine ? 0.1 : 0.5))
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus
    }
}
