// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// What a menu offers about MIDI, below everything else: to learn a knob or button for
// something, and to remove those that it has.
QtObject {
    id: root

    required property PopupMenu menu
    property list<var> entries

    // To be called before the menu opens. Each of the things has a path and a text for
    // its entry; also is another path whose knobs are to be shown with it.
    function prepare(things: list<var>) {
        const problem = Mixer.midi.problem;
        const all = [];
        for (const thing of things) {
            // A problem with one device or with the file does not keep others from working.
            all.push({ text: thing.text, usable: problem === "" || Mixer.midi.anyPresent, note: problem,
                       act: () => Mixer.learn(thing.path) });
            for (const path of [thing.path, thing.also ?? ""])
                for (const mapping of Mixer.midi.mappingsOf(path))
                    all.push({ text: qsTr("Remove %1 (%2)").arg(mapping.source).arg(mapping.device), usable: true, note: "",
                               act: () => Mixer.removeMapping(mapping.id) });
        }
        entries = all;
    }

    readonly property Instantiator made: Instantiator {
        model: root.entries
        delegate: MenuEntry {
            required property var modelData
            text: modelData.text
            usable: modelData.usable
            note: modelData.note
            onTriggered: modelData.act()
        }
        onObjectAdded: (index, object) => root.menu.addItem(object as Item)
        onObjectRemoved: (index, object) => root.menu.removeItem(object as Item)
    }
}
