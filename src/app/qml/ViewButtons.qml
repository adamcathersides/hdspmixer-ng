// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// What the mixer shows, as buttons, like the original hdspmixer has them: its rows, and
// whether all strips are for the selected output. Not for the matrix, as their keys.
PanelSection {
    id: root

    required property MixerView mixer

    title: qsTr("View")

    component Switch: ToggleButton {
        Layout.fillWidth: true
        Layout.preferredWidth: 1 // all the same
        implicitHeight: Theme.bevel ? 28 : 30
        accent: root.accent
        strength: enabled ? 1 : 0.4
        onColor: Theme.groupOn
        onTextColor: Theme.groupInk
    }
    component RowSwitch: Switch {
        required property int row
        on: root.mixer.rows[row].expanded
        onActivated: root.mixer.toggleRow(row)
    }

    GridLayout {
        width: root.width
        columns: 2
        columnSpacing: 6
        rowSpacing: 6

        RowSwitch {
            objectName: "viewInputs"
            row: 0
            text: qsTr("Inputs")
            tip: qsTr("Show or hide the inputs (1)")
        }
        RowSwitch {
            objectName: "viewPlaybacks"
            row: 1
            text: qsTr("Playbacks")
            tip: qsTr("Show or hide the playbacks (2)")
        }
        RowSwitch {
            objectName: "viewOutputs"
            row: 2
            text: qsTr("Outputs")
            tip: qsTr("Show or hide the outputs (3)")
        }
        Switch {
            objectName: "viewSubmix"
            text: qsTr("Submix")
            tip: on ? qsTr("All faders show the selected output. Switch off for per-strip outputs (S)")
                    : qsTr("Each strip has its own output. Switch on to show the selected output on all (S)")
            on: !Look.perStripOutputs
            onActivated: Look.perStripOutputs = on
        }
    }
}
