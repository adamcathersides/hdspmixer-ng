// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Dim, mono, the second pair of speakers, and talkback.
PanelSection {
    id: root

    required property Talkback talkback
    readonly property bool hasMain: Mixer.mainPair >= 0
    readonly property bool hasSpeakerB: hasMain && Mixer.speakerBPair >= 0
    readonly property bool hasTalk: hasMain && Mixer.talkInput >= 0

    function toggle(path: string, on: bool) {
        Mixer.set(path, on ? 0 : 1);
    }

    title: qsTr("Monitor")

    // Here and not in the buttons, which are hidden while the panel is folded.
    Shortcut { sequence: "D"; autoRepeat: false; enabled: root.enabled && root.hasMain; onActivated: root.toggle("/master/dim", Mixer.dim) }
    Shortcut { sequence: "O"; autoRepeat: false; enabled: root.enabled && root.hasMain; onActivated: root.toggle("/master/mono", Mixer.mono) }
    Shortcut { sequence: "B"; autoRepeat: false; enabled: root.enabled && root.hasSpeakerB; onActivated: root.toggle("/master/speakerB", Mixer.speakerB) }

    component Switch: ToggleButton {
        id: button
        required property string path
        Layout.fillWidth: true
        implicitHeight: Theme.bevel ? 28 : 30
        accent: root.accent
        onColor: Theme.monitorOn
        onTextColor: Theme.monitorInk
        onActivated: root.toggle(path, on)
        LearnArea { path: button.path }
    }

    Label {
        objectName: "noMain"
        width: root.width
        visible: !root.hasMain
        wrapMode: Text.Wrap
        lineHeight: 1.2
        color: Theme.dim
        text: qsTr("Right-click an output and choose Main to use dim, mono and talkback.")
    }
    RowLayout {
        width: root.width
        visible: root.hasMain
        spacing: 6

        Switch {
            objectName: "dim"
            path: "/master/dim"
            text: qsTr("Dim")
            tip: qsTr("Turn Main down by the dim level (D)")
            on: Mixer.dim
        }
        Switch {
            objectName: "mono"
            path: "/master/mono"
            text: qsTr("Mono")
            tip: qsTr("Play left and right on both speakers (O)")
            on: Mixer.mono
        }
        Switch {
            objectName: "speakerB"
            path: "/master/speakerB"
            visible: root.hasSpeakerB
            text: qsTr("Speaker B")
            tip: qsTr("Play the Main mix on speaker B instead of Main (B)")
            on: Mixer.speakerB
        }
    }
    TalkButton {
        objectName: "talk"
        width: root.width
        visible: root.hasTalk
        talkback: root.talkback
        accent: root.accent
    }
    PanelLevel {
        width: root.width
        visible: root.hasMain
        text: qsTr("Dim level")
        path: "/master/dimLevel"
        level: Mixer.dimLevel
        accent: root.accent
        field.objectName: "dimLevel"
    }
    PanelLevel {
        width: root.width
        visible: root.hasTalk
        text: qsTr("Talk level")
        path: "/talkback/level"
        level: Mixer.talkbackLevel
        accent: root.accent
        field.objectName: "talkLevel"
    }
}
