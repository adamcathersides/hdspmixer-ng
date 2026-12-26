// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Whether the meters of the inputs and of the playbacks show what comes after the fader.
// Only one line, so that the panel fits into a low window.
RowLayout {
    id: root

    property color accent: Theme.ink

    width: parent?.width ?? 0
    spacing: 4

    component Switch: ToggleButton {
        required property string setting // of Look
        objectName: setting
        implicitHeight: 22
        accent: root.accent
        onColor: Theme.groupOn
        onTextColor: Theme.groupInk
        on: Look[setting]
        tip: on ? qsTr("Post-fader: these meters show the level after the fader, mute and solo. Click for pre-fader.")
                : qsTr("Pre-fader: these meters show the level of the channel itself. Click for post-fader.")
        Accessible.name: qsTr("Post-fader meters: %1").arg(text)
        onActivated: Look[setting] = !on
    }

    Label {
        Layout.fillWidth: true
        text: qsTr("Post meters")
        color: Theme.dim
        Box { // as SectionTitle has
            x: -10
            y: -parent.y - 7
            width: root.width + 20
            height: root.height + 14
        }
    }
    Switch {
        setting: "inputsPostFader"
        Layout.preferredWidth: 46
        text: qsTr("Inputs")
    }
    Switch {
        setting: "playbacksPostFader"
        Layout.preferredWidth: 60
        text: qsTr("Playback")
    }
}
