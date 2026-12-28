// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// How far a view's content is scrolled, and the wheel's part in that.
QtObject {
    id: root

    property real x: 0
    property real y: 0
    property real viewWidth: 0
    property real viewHeight: 0
    property real covered: 0 // of the view's width, at the right
    readonly property real seenWidth: Math.max(0, viewWidth - Math.max(0, covered))
    property real contentWidth: 0
    property real contentHeight: 0
    readonly property real maxX: Math.max(0, contentWidth - seenWidth)
    readonly property real maxY: Math.max(0, contentHeight - viewHeight)
    // A wheel that scrolls must not turn what comes under the pointer.
    readonly property bool wheeling: pause.running

    onMaxXChanged: x = Math.min(x, maxX)
    onMaxYChanged: y = Math.min(y, maxY)

    readonly property Timer pause: Timer { interval: 350 }

    // The wheel may still be turning for another view.
    function hold() {
        pause.restart();
    }
    function wheel(event: WheelEvent) {
        const smooth = event.pixelDelta.x !== 0 || event.pixelDelta.y !== 0;
        const right = smooth ? event.pixelDelta.x / Theme.zoom : event.angleDelta.x * 0.7;
        const down = smooth ? event.pixelDelta.y / Theme.zoom : event.angleDelta.y * 0.7;
        // With nothing to scroll up or down, an ordinary wheel goes sideways.
        x = Math.max(0, Math.min(maxX, x - (maxY > 0 ? right : right + down)));
        y = Math.max(0, Math.min(maxY, y - down));
        pause.restart();
        Tips.hideAny();
    }

    // Brings a part of the content into view, scrolling as little as it takes.
    function reveal(left: real, width: real, top: real, height: real) {
        x = Math.max(0, Math.min(maxX, Math.max(left + width - seenWidth, Math.min(x, left))));
        y = Math.max(0, Math.min(maxY, Math.max(top + height - viewHeight, Math.min(y, top))));
    }
}
