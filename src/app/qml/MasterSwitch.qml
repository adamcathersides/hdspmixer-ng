// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Turns all mutes or all solos on or off at once: a label and a switch. It has a
// colour only while it silences something.
ToggleButton {
    id: root

    property int count: 0 // channels that are muted or soloed
    property color holdingColor: Theme.ink
    readonly property bool holding: on && count > 0

    implicitWidth: label.implicitWidth + track.width + 28
    implicitHeight: 28
    onColor: Theme.raised

    contentItem: Item {
        Label {
            id: label
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            font.weight: Font.DemiBold
            color: root.on ? Theme.ink : Theme.dim
        }
        Rectangle {
            id: track
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 14
            radius: 7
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
    }
}
