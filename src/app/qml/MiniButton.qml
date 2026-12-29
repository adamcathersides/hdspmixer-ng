// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Opens a small window with only the control room, or closes it.
ToggleButton {
    id: root

    property bool open: false
    objectName: "miniButton"
    implicitWidth: 24
    implicitHeight: 20
    plain: true
    tip: open ? qsTr("Close the mini window (N)") : qsTr("Mini window (N)")
    Accessible.role: Accessible.Button
    Accessible.checkable: false
    Accessible.name: tip

    // A window and its small one, filled while that is open
    Rectangle {
        x: 5
        y: 4
        width: 14
        height: 12
        color: "transparent"
        border.color: root.hovered || root.visualFocus ? Theme.ink : Theme.dim
        Rectangle {
            x: 8
            y: 2
            width: 4
            height: 8
            color: root.open ? root.accent : parent.border.color
        }
    }
}
