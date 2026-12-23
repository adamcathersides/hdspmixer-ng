// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// What makes Main quiet or different at the moment. Empty if nothing does.
Grid {
    id: root

    property bool vertical: false
    // Talkback dims Main. Where the word Talk is shown, that explains it.
    property bool showTalk: false
    readonly property string talk: qsTr("Talk")
    readonly property list<string> texts: {
        const on = [];
        if (Mixer.mainPair < 0)
            return on;
        if (Mixer.dim || Mixer.talkback && !showTalk)
            on.push(qsTr("Dim"));
        if (Mixer.mono)
            on.push(qsTr("Mono"));
        if (Mixer.speakerB && Mixer.speakerBPair >= 0)
            on.push(qsTr("B"));
        if (Mixer.talkback && showTalk)
            on.push(talk);
        return on;
    }

    columns: vertical ? 1 : 4
    spacing: vertical ? 4 : 2
    horizontalItemAlignment: Grid.AlignHCenter

    Repeater {
        model: root.texts
        RoleBadge {
            required property string modelData
            readonly property bool talks: root.showTalk && modelData === root.talk
            text: modelData
            lit: true
            litColor: talks ? Theme.talk : Theme.monitorOn
            litTextColor: talks ? Theme.talkInk : Theme.monitorInk
        }
    }
}
