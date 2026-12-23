// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The sign for a stereo pair: two rings, which interlock when linked.
Item {
    id: root

    property bool linked: true
    property color color: Theme.ink

    component Ring: Rectangle {
        y: (root.height - height) / 2
        width: 9
        height: 7
        radius: 3.5
        color: "transparent"
        border.width: Theme.square ? 1 : 1.5
        border.color: root.color
        Behavior on x { NumberAnimation { duration: Theme.transition } }
    }

    implicitWidth: 16
    implicitHeight: 7
    Ring { x: root.width / 2 - (root.linked ? 7 : 9.5) }
    Ring { x: root.width / 2 + (root.linked ? -2 : 0.5) }
}
