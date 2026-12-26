// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Whether mute and solo buttons have any effect, and what makes channels silent
// or red without being in view.
RowLayout {
    id: root

    property color accent: Theme.ink
    property bool tight: false // no room for more than a word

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
        tip: qsTr("Over detected. Click to reset all over indicators.")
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
        tip: qsTr("Clear all solos")
        Accessible.role: Accessible.Button
        onActivated: Mixer.clearSolos()
    }
    MasterSwitch {
        objectName: "muteMaster"
        text: Theme.bevel ? qsTr("Mute") : on || root.tight ? qsTr("Mutes") : qsTr("Mutes bypassed")
        accent: root.accent
        on: Mixer.muteMaster
        count: Mixer.muteCount
        holdingColor: Theme.mute
        holdingInk: Theme.muteInk
        tip: on ? qsTr("Bypass all mutes") : qsTr("Mutes bypassed. Click to re-enable.")
        Accessible.name: qsTr("Mute enable")
        onActivated: Mixer.set("/master/mute", on ? 0 : 1)
        LearnArea { path: "/master/mute" }
    }
    MasterSwitch {
        objectName: "soloMaster"
        text: Theme.bevel ? qsTr("Solo") : on || root.tight ? qsTr("Solos") : qsTr("Solos bypassed")
        accent: root.accent
        on: Mixer.soloMaster
        count: Mixer.soloCount
        holdingColor: Theme.solo
        holdingInk: Theme.soloInk
        tip: on ? qsTr("Bypass all solos") : qsTr("Solos bypassed. Click to re-enable.")
        Accessible.name: qsTr("Solo enable")
        onActivated: Mixer.set("/master/solo", on ? 0 : 1)
        LearnArea { path: "/master/solo" }
    }
}
