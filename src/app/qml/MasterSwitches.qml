// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Whether mute and solo buttons have any effect, and what makes channels silent
// or red without being in view.
RowLayout {
    id: root

    property color accent: Theme.ink

    spacing: 6

    ToggleButton {
        objectName: "clearOvers"
        implicitHeight: Theme.bevel ? 22 : 28
        visible: Mixer.meters.anyOver
        accent: root.accent
        on: true
        onColor: Theme.mute
        onTextColor: Theme.muteInk
        text: qsTr("Clear overs")
        tip: qsTr("A channel was too loud. Click to put out the over lights.")
        Accessible.role: Accessible.Button
        onActivated: Mixer.meters.clearOvers()
    }
    ToggleButton {
        objectName: "clearSolos"
        implicitHeight: Theme.bevel ? 22 : 28
        visible: Mixer.soloCount > 0
        accent: root.accent
        on: true
        onColor: Theme.solo
        onTextColor: Theme.soloInk
        text: Mixer.soloCount === 1 ? qsTr("Clear solo") : qsTr("Clear %1 solos").arg(Mixer.soloCount)
        tip: qsTr("Release all solo buttons")
        Accessible.role: Accessible.Button
        onActivated: Mixer.clearSolos()
    }
    MasterSwitch {
        objectName: "muteMaster"
        text: qsTr("Mute")
        accent: root.accent
        on: Mixer.muteMaster
        count: Mixer.muteCount
        holdingColor: Theme.mute
        holdingInk: Theme.muteInk
        tip: on ? qsTr("Turn all mutes off for now") : qsTr("All mutes are off. Click to use them again.")
        Accessible.name: qsTr("Mutes in use")
        onActivated: Mixer.set("/master/mute", on ? 0 : 1)
        LearnArea { path: "/master/mute" }
    }
    MasterSwitch {
        objectName: "soloMaster"
        text: qsTr("Solo")
        accent: root.accent
        on: Mixer.soloMaster
        count: Mixer.soloCount
        holdingColor: Theme.solo
        holdingInk: Theme.soloInk
        tip: on ? qsTr("Turn all solos off for now") : qsTr("All solos are off. Click to use them again.")
        Accessible.name: qsTr("Solos in use")
        onActivated: Mixer.set("/master/solo", on ? 0 : 1)
        LearnArea { path: "/master/solo" }
    }
}
