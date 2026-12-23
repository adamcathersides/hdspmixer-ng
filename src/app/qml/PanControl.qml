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
    readonly property real shownValue: mouse.shownValue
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
        mouse.cancel();
    }
    function step(by: real) {
        if (!visible || !enabled || dragging)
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
    onStereoChanged: cancel() // it means something else now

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
        case Qt.Key_Home: if (visible && !dragging) edited(defaultValue); break;
        default: return;
        }
        event.accepted = true;
    }

    component Marker: Rectangle {
        property real at
        x: Math.round(y + at * (root.width - 2 * y - width))
        y: Theme.corner(1) // as far from every edge
        width: Theme.panMark.a > 0 ? 4 : 5
        height: root.height - 2 * y
        radius: Theme.corner(2)
        color: Theme.panMark.a > 0 ? Theme.panMark : root.accent
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.corner(3)
        color: Theme.well
    }
    Rectangle {
        x: Math.round((parent.width - 1) / 2)
        y: Theme.square ? parent.height - 4 : 3
        width: 1
        height: Theme.square ? 4 : parent.height - 6
        color: Theme.line
    }
    Rectangle {
        x: Math.min(first.x, second.x) + 2
        y: 4
        width: Math.abs(first.x - second.x)
        height: parent.height - 8
        color: Theme.panMark.a > 0 ? Theme.panMark : root.accent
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

    DragArea {
        id: mouse
        anchors.fill: parent
        cursorShape: Qt.SizeHorCursor
        control: root
        value: root.value
        travel: width - 7
        wheelAdjusts: root.wheelAdjusts
        onStarted: x => {
            // Reversed when holding the partner's marker.
            const toFirst = Math.abs(x - first.x - 2.5), toSecond = Math.abs(x - second.x - 2.5);
            reversed = root.stereo && (toFirst === toSecond ? x > width / 2 : toSecond < toFirst);
            root.editStarted();
        }
        onMoved: value => root.edited(value)
        onPositionChanged: if (dragging) Tips.showNow(root, root.text)
        onFinished: {
            Tips.hide(root);
            root.editFinished();
        }
        onResetRequested: root.edited(root.defaultValue)
        onStepped: (notches, fine) => root.step(notches * (fine ? 0.005 : 0.02) * (root.stereo ? -1 : 1))
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus
    }
}
