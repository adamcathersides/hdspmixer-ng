// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A black box with a tick in it, or none.
Rectangle {
    id: root

    property bool on: false

    width: 17
    height: 17
    color: Theme.bevel?.tickGround ?? Theme.well
    border.color: Theme.bevel?.boxLine ?? Theme.line

    Canvas {
        readonly property color ink: Theme.ink
        anchors.centerIn: parent
        width: 15
        height: 15
        visible: root.on
        onInkChanged: requestPaint()
        onPaint: {
            const c = getContext("2d");
            c.reset();
            c.strokeStyle = ink;
            c.lineWidth = 2;
            c.beginPath();
            c.moveTo(3, 7.5);
            c.lineTo(6, 11.3);
            c.lineTo(12, 3);
            c.stroke();
        }
    }
}
