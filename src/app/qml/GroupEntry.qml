// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The four groups of a kind in a strip's menu, side by side. The menu stays open for
// more than one of them.
MenuEntry {
    id: root

    property int members: 0 // the groups it is in; bit 0 for the first
    property int at: 0 // where the keyboard is
    signal groupToggled(int group, bool member)

    function toggle(group: int) {
        groupToggled(group, !(members & 1 << group));
    }

    onHighlightedChanged: at = 0
    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Left: at = Math.max(0, at - 1); break;
        case Qt.Key_Right: at = Math.min(3, at + 1); break;
        case Qt.Key_Space:
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (!event.isAutoRepeat)
                toggle(at);
            break;
        default: return;
        }
        event.accepted = true;
    }

    contentItem: Item {
        Label {
            x: 11
            height: parent.height
            verticalAlignment: Text.AlignVCenter
            text: root.text
        }
        MouseArea { anchors.fill: parent } // or a click beside the four would close the menu
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Repeater {
                model: 4
                ToggleButton {
                    id: choice
                    required property int index
                    objectName: "choice" + (index + 1)
                    implicitWidth: 31
                    implicitHeight: 22
                    focusPolicy: Qt.NoFocus // the menu has it
                    on: root.members & 1 << index
                    onColor: Theme.bevel ? Theme.groupOn : Theme.monitorOn
                    onTextColor: Theme.bevel ? Theme.groupInk : Theme.monitorInk
                    text: on ? (index + 1) + " \u2713" : index + 1
                    Accessible.name: root.text + " " + (index + 1)
                    onActivated: root.toggle(index)
                    FocusRing {
                        visible: root.visualFocus && root.at === choice.index
                    }
                }
            }
        }
    }
}
