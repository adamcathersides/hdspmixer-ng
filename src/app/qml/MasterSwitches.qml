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

    component Master: ToggleButton {
        id: master
        property string what
        property string path
        implicitWidth: 78
        implicitHeight: 28
        accent: root.accent
        // Being on is the normal state, so it is off that stands out.
        text: on ? qsTr("%1 on").arg(what) : qsTr("%1 off").arg(what)
        onTextColor: Theme.dim
        onActivated: Mixer.set(path, on ? 0 : 1)
    }

    ToggleButton {
        objectName: "clearOvers"
        implicitHeight: 28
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
        implicitHeight: 28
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
    Master {
        objectName: "muteMaster"
        what: qsTr("Mutes")
        path: "/master/mute"
        on: Mixer.muteMaster
        tip: on ? qsTr("Mute buttons work. Click to hear all muted channels.") : qsTr("Mute buttons have no effect now. Click to use them again.")
    }
    Master {
        objectName: "soloMaster"
        what: qsTr("Solos")
        path: "/master/solo"
        on: Mixer.soloMaster
        tip: on ? qsTr("Solo buttons work. Click to ignore them.") : qsTr("Solo buttons have no effect now. Click to use them again.")
    }
}
