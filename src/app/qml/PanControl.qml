// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Pan of one strip, or the width of a stereo strip: then the first strip's pan
// is value, the other's is partnerValue, and they move in mirror image.
T.Control {
    id: root

    property real value: 0.5 // 0 left, 1 right
    property bool stereo: false
    property real partnerValue: 1
    property color accent: Theme.ink
    property bool wheelAdjusts: true
    readonly property real defaultValue: stereo ? 0 : 0.5
    readonly property bool dragging: mouse.dragging
    readonly property real shownValue: dragging ? Math.max(0, Math.min(1, mouse.wanted)) : value
    readonly property real shownPartner: dragging ? 1 - shownValue : partnerValue
    readonly property string text: {
        if (!stereo)
            return side(shownValue);
        // Linked, but not yet moved together.
        if (Math.abs(shownPartner - (1 - shownValue)) > 0.005)
            return qsTr("%1 and %2").arg(side(shownValue)).arg(side(shownPartner));
        const width = Math.round((1 - 2 * shownValue) * 100);
        return width < 0 ? qsTr("Width %1%, sides swapped").arg(-width) : qsTr("Width %1%").arg(width);
    }
    signal editStarted
    signal edited(real value)
    signal editFinished

    function side(pan: real): string {
        const amount = Math.round((pan - 0.5) * 200);
        return amount === 0 ? qsTr("Centre") : amount < 0 ? qsTr("Left %1%").arg(-amount) : qsTr("Right %1%").arg(amount);
    }
    function cancel() {
        mouse.finish();
    }
    function step(by: real) {
        if (dragging)
            return;
        // Rounded, so that steps from either side meet the centre.
        edited(Math.max(0, Math.min(1, Math.round((value + by) * 1000) / 1000)));
        if (Tips.item === root)
            Tips.showNow(root, text);
    }

    implicitHeight: 13
    focusPolicy: Qt.StrongFocus
    onEnabledChanged: if (!enabled) cancel()
    onVisibleChanged: if (!visible) cancel()

    readonly property real minimumValue: 0
    readonly property real maximumValue: 1
    Accessible.role: Accessible.Slider
    Accessible.description: text
    Accessible.onIncreaseAction: step(0.02)
    Accessible.onDecreaseAction: step(-0.02)

    Keys.onPressed: event => {
        // On a stereo strip the keys move the right marker, as if to widen it.
        const by = (event.modifiers & Qt.ShiftModifier ? 0.005 : 0.02) * (stereo ? -1 : 1);
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return;
        switch (event.key) {
        case Qt.Key_Left: step(-by); break;
        case Qt.Key_Right: step(by); break;
        case Qt.Key_Home: if (!dragging) edited(defaultValue); break;
        default: return;
        }
        event.accepted = true;
    }

    component Marker: Rectangle {
        property real at
        x: Math.round(1 + at * (root.width - 2 - width))
        y: 1
        width: 5
        height: root.height - 2
        radius: 2
        color: root.accent
    }

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: Theme.well
    }
    Rectangle {
        x: Math.round((parent.width - 1) / 2)
        y: 3
        width: 1
        height: parent.height - 6
        color: Theme.line
    }
    Rectangle {
        x: Math.min(first.x, second.x) + 2
        y: 4
        width: Math.abs(first.x - second.x)
        height: parent.height - 8
        color: root.accent
        opacity: 0.35
        visible: root.stereo
    }
    Marker {
        id: first
        objectName: "marker"
        at: root.shownValue
    }
    Marker {
        id: second
        objectName: "partnerMarker"
        at: root.shownPartner
        visible: root.stereo
    }

    HoverHandler {
        onHoveredChanged: if (!root.dragging) hovered ? Tips.show(root, root.text) : Tips.hide(root)
    }

    MouseArea {
        id: mouse

        property bool dragging: false
        property bool mirrored: false // holding the partner's marker
        property real wanted: 0
        property real lastX: 0

        function finish() {
            if (!dragging)
                return;
            dragging = false;
            Tips.hide(root);
            root.editFinished();
        }

        anchors.fill: parent
        cursorShape: Qt.SizeHorCursor
        preventStealing: true
        onPressed: event => {
            root.forceActiveFocus(Qt.MouseFocusReason);
            root.focusReason = Qt.MouseFocusReason; // also if it had the focus
            lastX = event.x;
            wanted = root.value;
            const toFirst = Math.abs(event.x - first.x - 2.5), toSecond = Math.abs(event.x - second.x - 2.5);
            mirrored = root.stereo && (toFirst === toSecond ? event.x > width / 2 : toSecond < toFirst);
            dragging = true;
            root.editStarted();
        }
        onPositionChanged: event => {
            if (!dragging)
                return;
            const before = root.shownValue;
            const fine = event.modifiers & Qt.ShiftModifier ? 0.1 : 1;
            wanted += (event.x - lastX) / (width - 7) * fine * (mirrored ? -1 : 1);
            lastX = event.x;
            if (root.shownValue !== before)
                root.edited(root.shownValue);
            Tips.showNow(root, root.text);
        }
        onReleased: finish()
        onCanceled: finish()
        onDoubleClicked: {
            finish();
            root.edited(root.defaultValue);
        }
        onWheel: event => {
            const delta = event.angleDelta;
            if (!root.wheelAdjusts || Math.abs(delta.y) <= Math.abs(delta.x)) {
                event.accepted = false;
                return;
            }
            const notches = delta.y / 120 * (event.inverted ? -1 : 1);
            root.step(notches * (event.modifiers & Qt.ShiftModifier ? 0.005 : 0.02) * (root.stereo ? -1 : 1));
        }
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus
    }
}
