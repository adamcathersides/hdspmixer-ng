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
    property real waitingAt: -1 // where a MIDI knob is that has no effect yet, or -1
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
                    x: Theme.cap ? groove.x + 1 - Theme.cap.marksLeft : Math.round((root.width - width) / 2)
                    y: Math.round((1 - Levels.toPosition(level, root.maxLevel)) * root.travel + cap.height / 2)
                    width: Theme.cap?.marksWidth ?? Math.min(root.width - 4, 24)
                    height: 1
                    color: Theme.ticks
                    visible: level <= root.maxLevel
                }
            }
        }
    }
    // 0 dB
    Rectangle {
        x: Theme.cap ? groove.x + 1 - Theme.cap.marksLeft : Math.round((parent.width - width) / 2)
        y: Math.round((1 - root.defaultPosition) * root.travel + cap.height / 2)
        width: Theme.cap?.marksWidth ?? Math.min(parent.width - 4, cap.width)
        height: 1
        color: Theme.line
    }
    Rectangle {
        id: groove
        x: Math.round((parent.width - width) / 2)
        y: cap.height / 2 - 5
        width: Theme.grooveWidth
        height: cap.y - y + 2 // neither part goes on behind the cap, which would show in a dimmed one
        radius: Theme.corner(width / 2)
        color: Theme.groove
        visible: height > 0
        Rectangle {
            x: 1
            width: 1
            height: parent.height
            color: Theme.grooveEdge
            visible: color.a > 0
        }
    }
    Rectangle {
        x: groove.x
        y: cap.y + cap.height - 2
        width: Theme.grooveWidth
        height: cap.height / 2 + root.travel + 5 - y
        radius: Theme.corner(width / 2)
        color: Qt.tint(Theme.groove, Qt.alpha(root.accent, Theme.grooveTint))
        visible: height > 0
        Rectangle {
            x: 1
            width: 1
            height: parent.height
            color: Theme.grooveEdge
            visible: color.a > 0
        }
    }
    // The cap's shadow
    Rectangle {
        x: cap.x - 1
        y: cap.y + 2
        width: cap.width + 2
        height: cap.height + 2
        radius: Theme.capRadius + 1
        color: Theme.shadow
        visible: color.a > 0
    }
    Rectangle {
        id: cap
        objectName: "handle"
        x: Math.round((parent.width - width) / 2)
        readonly property real at: (1 - root.shownPosition) * root.travel
        y: Theme.cap ? Math.round(at) : at // its ribs are sharp only on whole pixels
        width: Math.min(parent.width, Theme.cap?.width ?? 46)
        height: 20
        radius: Theme.capRadius
        color: "transparent"
        border.color: Theme.capLine
        border.width: Theme.capLine.a > 0 && !Theme.cap ? 1 : 0
        gradient: Theme.cap ? null : plainFace
        Gradient {
            id: plainFace
            GradientStop { position: 0; color: Theme.capTop }
            GradientStop { position: 0.45; color: Theme.capAbove }
            GradientStop { position: 0.55; color: Theme.capBelow }
            GradientStop { position: 1; color: Theme.capBottom }
        }

        Loader {
            anchors.fill: parent
            active: Theme.cap !== null
            sourceComponent: RibbedCap {}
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
            visible: !Theme.cap
        }
    }

    Rectangle {
        objectName: "waitingMark"
        y: Math.round((1 - root.waitingAt) * root.travel + cap.height / 2) - 1
        width: root.width
        height: 3
        color: Theme.warning
        visible: root.waitingAt >= 0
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
        doubleClickResets: Look.faderDoubleClick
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
