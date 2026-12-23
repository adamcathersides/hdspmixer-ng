// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Which of the two views the window shows.
Rectangle {
    id: root

    property bool matrix: false
    property color accent: Theme.ink
    signal chosen(bool matrix)

    implicitWidth: row.width + 6
    implicitHeight: 34
    radius: 6
    color: Theme.well

    component Choice: ToggleButton {
        required property bool isMatrix
        implicitWidth: 62
        implicitHeight: 28
        accent: root.accent
        on: root.matrix === isMatrix
        plain: true
        onActivated: root.chosen(isMatrix)
        Accessible.role: Accessible.RadioButton
    }
    Row {
        id: row
        x: 3
        y: 3
        Choice {
            objectName: "showMixer"
            isMatrix: false
            text: qsTr("Mixer")
        }
        Choice {
            objectName: "showMatrix"
            isMatrix: true
            text: qsTr("Matrix")
        }
    }
}
