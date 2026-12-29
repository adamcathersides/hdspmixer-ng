// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Makes the window as small as the control room, or full again.
ToggleButton {
    id: root

    property bool mini: false
    objectName: "miniButton"
    implicitWidth: 24
    implicitHeight: 20
    plain: true
    tip: mini ? qsTr("Full window (N)") : qsTr("Mini window (N)")
    Accessible.role: Accessible.Button
    Accessible.checkable: false
    Accessible.name: tip

    // A window, and what stays of it, or what comes back
    Rectangle {
        x: 5
        y: 4
        width: 14
        height: 12
        color: "transparent"
        border.color: root.hovered || root.visualFocus ? Theme.ink : Theme.dim
        Rectangle {
            x: root.mini ? 2 : 8
            y: 2
            width: root.mini ? 10 : 4
            height: 8
            color: parent.border.color
        }
    }
}
