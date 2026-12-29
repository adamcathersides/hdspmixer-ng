// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests of the snapshots share.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    readonly property string level: "/input/1/send/1/level"

    function row(slot) { return child("snapshot" + (slot + 1)); }
    function part(slot, name) { return findChild(row(slot), name); }
    function menu() { return child("snapshots").menu; }
    // Different levels in the first so many
    function fill(count) {
        for (let slot = 0; slot < count; ++slot) {
            Mixer.set(level, (slot + 1) / 10);
            Mixer.storeSnapshot(slot);
            tryCompare(row(slot), "active", true);
        }
        tryCompare(Mixer, "canUndo", true);
        waitForRendering(main.contentItem, 100);
    }
    function openMenu(slot) {
        mouseClick(row(slot), 60, 10, Qt.RightButton);
        tryCompare(menu(), "opened", true);
    }
    function pick(slot, action) {
        openMenu(slot);
        choose(menu(), action);
    }
}
