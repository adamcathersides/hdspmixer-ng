// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// What a right-click on a strip offers. It remembers the channel, not the strip,
// which may show another one later. MixerView closes it when strips move.
PopupMenu {
    id: root

    property int row
    property int channel
    property string levelPath
    property bool stereo // a linked pair, of which channel is the first
    readonly property bool output: row === 2
    readonly property int pair: channel >> 1
    readonly property string role: Mixer.mainPair === pair ? "main" : Mixer.speakerBPair === pair ? "speakerB"
        : Mixer.phonesPairs.includes(pair) ? "phones" + (Mixer.phonesPairs.indexOf(pair) + 1) : "none"
    readonly property bool talks: Mixer.talkInput >= 0 && (Mixer.talkInput === channel || stereo && Mixer.talkInput === channel + 1)
    property bool hidden // and shown for the moment
    property bool hideable
    signal renameRequested(int row, int channel)
    signal hideRequested(int row, int pair, bool hidden)

    // The part is one of those of Strip.partAt.
    function openFor(strip: Strip, x: real, y: real, part = "level") {
        row = strip.row;
        channel = strip.strip.channel;
        levelPath = strip.levelPath;
        stereo = strip.stereo;
        hidden = first.model.hiddenPairs.includes(pair);
        hideable = Mixer.canHide(row, pair);
        const names = { level: qsTr("Learn MIDI for the fader"), pan: qsTr("Learn MIDI for the pan"),
                        mute: qsTr("Learn MIDI for the mute"), solo: qsTr("Learn MIDI for the solo") };
        learn.prepare([{ path: strip.pathOf(part), text: names[part], also: stereo ? strip.pathOf(part, true) : "" }]);
        popup(strip, x, y);
    }

    LearnEntries {
        id: learn
        menu: root
    }
    StripData {
        id: first
        model: [Mixer.inputs, Mixer.playbacks, Mixer.outputs][root.row]
        channel: root.channel
    }
    StripData {
        id: second
        model: first.model
        channel: root.stereo ? root.channel + 1 : -1
    }
    component Groups: GroupEntry {
        required property string kind // see MixerClient::setGroupMember
        onGroupToggled: (group, member) => Mixer.setGroupMember(kind, group, root.row, root.channel, member)
    }
    component RoleEntry: MenuEntry {
        required property string use // see MixerClient::setRole
        offered: root.output
        marks: true
        chosen: root.role === use
        onTriggered: Mixer.setRole(root.pair, use)
    }

    contentWidth: 226

    MenuEntry {
        text: qsTr("Reset to 0 dB")
        onTriggered: Mixer.set(root.levelPath, 1)
    }
    MenuEntry {
        text: qsTr("Rename")
        onTriggered: root.renameRequested(root.row, root.channel)
    }
    MenuEntry {
        objectName: "hide"
        text: root.hidden ? qsTr("Show") : qsTr("Hide")
        usable: root.hidden || root.hideable
        onTriggered: root.hideRequested(root.row, root.pair, !root.hidden)
    }
    Groups {
        kind: "fader"
        text: qsTr("Fader group")
        members: first.faderGroups | second.faderGroups
    }
    Groups {
        kind: "mute"
        text: qsTr("Mute group")
        offered: !root.output
        members: first.muteGroups | second.muteGroups
    }
    Groups {
        kind: "solo"
        text: qsTr("Solo group")
        offered: !root.output
        members: first.soloGroups | second.soloGroups
    }
    T.MenuSeparator {
        objectName: "useAs"
        visible: root.output
        enabled: false // no place for the keyboard
        implicitWidth: root.contentWidth
        height: root.output ? 31 : 0
        contentItem: Item {
            Rectangle {
                y: 4
                width: parent.width
                height: 1
                color: Theme.popupLine
            }
            Label {
                x: 11
                y: 11
                text: qsTr("Use as")
                font.pixelSize: Theme.sectionFontSize
                color: Theme.dim
            }
        }
    }
    RoleEntry { text: qsTr("None"); use: "none" }
    RoleEntry { text: qsTr("Main"); use: "main" }
    RoleEntry {
        text: qsTr("Speaker B")
        note: qsTr("Receives the Main mix when enabled, otherwise silent")
        use: "speakerB"
    }
    RoleEntry { text: qsTr("Phones 1"); use: "phones1" }
    RoleEntry { text: qsTr("Phones 2"); use: "phones2" }
    RoleEntry { text: qsTr("Phones 3"); use: "phones3" }
    RoleEntry { text: qsTr("Phones 4"); use: "phones4" }
    MenuEntry {
        text: qsTr("Use as talkback mic")
        offered: root.row === 0
        marks: true
        chosen: root.talks
        onTriggered: Mixer.setTalkInput(chosen ? -1 : root.channel)
    }
}
