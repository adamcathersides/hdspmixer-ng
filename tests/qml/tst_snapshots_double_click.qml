// SPDX-License-Identifier: GPL-2.0-or-later
// Double-clicks in the menu of a snapshot and on its questions.
import QtQuick
import QtTest
import Hdspmixer
import Rig

SnapshotCase {
    name: "SnapshotsDoubleClick"

    // The second click of a double-click must not hit what is under the menu.
    function test_doubleClickInTheMenu() {
        fill(8);
        openMenu(1);
        waitForRendering(main.contentItem, 100);
        const store = entry(menu(), "Store");
        const at = store.mapToItem(main.contentItem, 20, 10);
        mouseClick(main.contentItem, at.x, at.y);
        mouseClick(main.contentItem, at.x, at.y);
        wait(50);
        verify(row(7).active);
        verify(row(1).asking);
    }

    // Nor what moves under it when the question goes.
    function test_doubleClickOnAnAnswer_data() {
        const all = [];
        for (const action of ["Store", "Clear"])
            for (const answer of ["confirm", "cancel"])
                for (const filled of [2, 8])
                    all.push({ tag: [action, answer, filled].join(), action: action, answer: answer, filled: filled });
        return all;
    }
    function test_doubleClickOnAnAnswer(data) {
        fill(data.filled);
        Mixer.recallSnapshot(0);
        tryCompare(row(0), "active", true);
        for (const slot of [0, data.filled - 1]) {
            if (!row(slot).filled)
                continue;
            const others = [];
            for (let i = 0; i < 8; ++i)
                others.push(row(i).filled);
            const active = [...Array(8).keys()].find(i => row(i).active);
            pick(slot, data.action);
            tryCompare(row(slot), "asking", true);
            waitForRendering(main.contentItem, 100);
            const button = part(slot, data.answer);
            const at = button.mapToItem(main.contentItem, button.width / 2, button.height / 2);
            mouseClick(main.contentItem, at.x, at.y);
            verify(!row(slot).asking);
            waitForRendering(main.contentItem, 100);
            mouseClick(main.contentItem, at.x, at.y);
            wait(100);
            for (let i = 0; i < 8; ++i) {
                if (i !== slot)
                    compare(row(i).filled, others[i], "slot " + i);
                if (i !== slot && i !== active)
                    verify(!row(i).active, "slot " + i);
            }
            wait(500);
        }
    }
}
