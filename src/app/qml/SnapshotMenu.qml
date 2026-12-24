// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// What a right-click on a snapshot offers.
PopupMenu {
    id: root

    property SnapshotRow row

    function openFor(which: SnapshotRow, x: real, y: real) {
        row = which;
        const path = "/snapshot/" + (which.index + 1);
        learn.prepare([{ path: path + "/recall", text: qsTr("Learn MIDI to recall") },
                       { path: path + "/store", text: qsTr("Learn MIDI to store") }]);
        popup(which, x, y);
    }

    contentWidth: 226

    LearnEntries {
        id: learn
        menu: root
    }

    MenuEntry {
        text: qsTr("Recall")
        offered: root.row?.filled ?? false
        onTriggered: root.row.recall()
    }
    MenuEntry {
        text: qsTr("Store")
        onTriggered: root.row.store()
    }
    MenuEntry {
        text: qsTr("Rename")
        onTriggered: root.row.rename()
    }
    // Always, because the slot may have a mix for another sample rate.
    MenuEntry {
        text: qsTr("Clear")
        onTriggered: root.row.ask("clear")
    }
}
