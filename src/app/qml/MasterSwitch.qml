// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Turns all mutes or all solos on or off at once: a label and a switch. It has a
// colour only while it silences something. With raised edges it is a button that is lit
// while it is on, or, if it is plain, a box to tick.
ToggleButton {
    id: root

    property int count: 0 // channels that are muted or soloed
    property color holdingColor: Theme.ink
    property color holdingInk: Theme.accentInk
    readonly property bool holding: on && count > 0

    readonly property bool button: Theme.bevel !== null && !plain
    implicitWidth: button ? Math.max(56, label.implicitWidth + 16) : label.implicitWidth + track.width + 28
    implicitHeight: button ? 22 : 28
    onColor: button ? holdingColor : Theme.raised

    contentItem: Item {
        Label {
            id: label
            x: root.button ? Math.round((parent.width - width) / 2) : 10
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            font.weight: Theme.strongWeight
            font.pixelSize: root.button ? Theme.controlFontSize : Theme.fontSize
            font.capitalization: root.button ? Font.AllUppercase : Font.MixedCase
            color: root.button && root.on ? root.holdingInk : root.on ? Theme.ink : Theme.dim
        }
        Rectangle {
            id: track
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 14
            radius: 7
            visible: !Theme.bevel
            color: root.holding ? root.holdingColor : root.on ? Theme.switchOn : Theme.well
            border.color: root.on ? "transparent" : Theme.faint
            Behavior on color { ColorAnimation { duration: Theme.transition } }

            Rectangle {
                x: root.on ? parent.width - width - 2 : 2
                y: 2
                width: 10
                height: 10
                radius: 5
                color: root.on ? Theme.switchKnob : Theme.faint
                Behavior on x { NumberAnimation { duration: Theme.transition } }
            }
        }
        Loader {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            active: Theme.bevel !== null && root.plain
            sourceComponent: TickBox { on: root.on }
        }
    }
}
