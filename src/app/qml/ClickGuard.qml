// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// After a click that moved something or closed a menu, the second one of a double-click must
// not hit what is there now. This covers that place for a moment, and no more than where a
// second click makes a double-click.
MouseArea {
    property real zoom: Theme.zoom // of what it is in
    readonly property int reach: Math.ceil(Application.styleHints.mouseDoubleClickDistance / zoom)
    readonly property alias active: timer.running

    function coverAt(at: point) {
        x = Math.round(at.x) - reach;
        y = Math.round(at.y) - reach;
        start();
    }
    function start() {
        timer.restart();
    }

    width: 2 * reach + 1
    height: width
    visible: active

    Timer {
        id: timer
        interval: Application.styleHints.mouseDoubleClickInterval
    }
}
