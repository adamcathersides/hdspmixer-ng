// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Shows the settings: three little sliders.
ToggleButton {
    id: root

    implicitWidth: 34
    implicitHeight: 28
    tip: qsTr("Settings (Ctrl+,)")
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Settings")

    contentItem: Item {
        id: icon
        readonly property color ink: root.on ? root.onTextColor : root.hovered ? Theme.ink : Theme.dim

        Repeater {
            model: [8, 2, 6] // where the knobs are
            Item {
                required property int modelData
                required property int index
                x: 9
                y: 7 + 5 * index
                Rectangle {
                    y: 1
                    width: 16
                    height: 2
                    radius: 1
                    color: icon.ink
                    opacity: 0.55
                }
                Rectangle {
                    x: parent.modelData
                    width: 5
                    height: 4
                    radius: 1
                    color: icon.ink
                }
            }
        }
    }
}
