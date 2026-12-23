// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The ground of a button: flat, or with raised edges if the theme has them.
Rectangle {
    id: root

    property color ground
    property bool raised: true
    property bool lit: false // its edges take the ground's hue
    property bool outlined: true // where it is flat
    property bool instant: false
    property color shown: ground
    Behavior on shown {
        enabled: !root.instant
        ColorAnimation { duration: Theme.transition }
    }
    readonly property bool bevelled: raised && Theme.bevel !== null

    radius: Theme.buttonRadius
    border.color: Theme.buttonLine
    border.width: !bevelled && outlined && Theme.buttonLine.a > 0 ? 1 : 0
    color: bevelled ? "transparent" : shown

    Loader {
        anchors.fill: parent
        active: root.bevelled
        sourceComponent: Bevel {
            radius: root.radius
            line: (root.lit ? Theme.bevel?.litLine(face) : Theme.buttonLine) ?? "transparent"
            light: (root.lit ? Theme.bevel?.litLight(face) : Theme.bevel?.light) ?? "transparent"
            shade: (root.lit ? Theme.bevel?.litShade(face) : Theme.bevel?.shade) ?? "transparent"
            face: root.shown
            below: Theme.bevel?.below(face) ?? face
        }
    }
}
