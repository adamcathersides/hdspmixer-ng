// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Which of the views the window shows.
Rectangle {
    id: root

    property string current: "mixer" // or "matrix" or "meters"
    property bool tight: false
    property color accent: Theme.ink
    signal chosen(string view)

    implicitWidth: row.width + (Theme.bevel ? 0 : 6)
    implicitHeight: 34
    radius: 6
    color: Theme.bevel ? "transparent" : Theme.well

    component Choice: ToggleButton {
        required property string view
        implicitWidth: Theme.bevel ? Math.ceil(contentItem.implicitWidth) : root.tight ? 48 : 62
        ticks: true
        implicitHeight: 28
        accent: root.accent
        on: root.current === view
        plain: true
        onActivated: root.chosen(view)
        Accessible.role: Accessible.RadioButton
    }
    Row {
        id: row
        x: Theme.bevel ? 0 : 3
        y: 3
        spacing: Theme.bevel ? 12 : 0
        Choice {
            objectName: "showMixer"
            view: "mixer"
            text: qsTr("Mixer")
        }
        Choice {
            objectName: "showMatrix"
            view: "matrix"
            text: qsTr("Matrix")
        }
        Choice {
            objectName: "showMeters"
            view: "meters"
            text: qsTr("Meters")
        }
    }
}
