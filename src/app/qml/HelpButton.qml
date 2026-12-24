// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Shows the help.
ToggleButton {
    implicitWidth: 34
    implicitHeight: 28
    text: "?"
    tip: qsTr("Help (F1)")
    Accessible.role: Accessible.Button
    Accessible.checkable: false
    Accessible.name: qsTr("Help")
}
