// SPDX-License-Identifier: GPL-2.0-or-later
// The snapshots in the control panel, and undo and redo.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    name: "Snapshots"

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

    // --- Rows

    function test_rows() {
        for (let slot = 0; slot < 8; ++slot) {
            compare(part(slot, "number").text, String(slot + 1));
            compare(part(slot, "name").text, "Snapshot " + (slot + 1));
            verify(!row(slot).filled && !row(slot).active);
            compare(part(slot, "state").text, "");
        }
        verify(!child("snapshot9"));
        fill(1);
        Mixer.renameSnapshot(0, "Tracking");
        tryCompare(part(0, "name"), "text", "Tracking");
        verify(row(0).filled && row(0).active);
        compare(part(0, "state").text, "");
        Mixer.set(level, 0.77);
        tryCompare(part(0, "state"), "text", "edited");
        verify(!row(1).active);
        verify(row(0).Accessible.description.includes("edited"));
    }

    function test_longNames() {
        fill(1);
        Mixer.renameSnapshot(0, "A rather long name for a snapshot of the whole mix");
        Mixer.set(level, 0.77);
        tryCompare(part(0, "state"), "text", "edited");
        waitForRendering(main.contentItem, 100);
        const name = part(0, "name"), state = part(0, "state");
        verify(name.truncated);
        verify(name.x + name.width <= state.x);
        verify(state.x + state.width <= row(0).width);
        mouseMove(row(0), 60, 10);
        tryCompare(Tips, "visible", true);
        verify(Tips.text.startsWith("A rather long name for a snapshot of the whole mix"));
    }

    function test_clickRecalls() {
        fill(2);
        mouseClick(row(0));
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
        tryCompare(row(0), "active", true);
        verify(!row(1).active);
        near(strip(0, 0).strip.level, 0.1);
        row(1).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryVerify(() => Math.abs(Rig.value(level) - 0.2) < 1e-3);
        row(0).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
    }

    function test_clickOnAnEmptyOneStores() {
        Mixer.set(level, 0.4);
        mouseClick(row(4)); // twice, as many people do
        mouseClick(row(4));
        tryCompare(row(4), "filled", true);
        wait(50);
        verify(row(4).active && !row(4).modified);
        verify(!row(4).asking);
        Mixer.set(level, 0.9);
        mouseClick(row(4));
        tryVerify(() => Math.abs(Rig.value(level) - 0.4) < 1e-3);
    }

    function test_keys() {
        fill(3);
        keyClick("1", Qt.ControlModifier);
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
        verify(mixer().rows[0].expanded); // the plain digit folds it
        keyClick("8", Qt.ControlModifier); // stores nothing
        wait(50);
        verify(!row(7).filled && row(0).active);
        keyClick("x"); // also in the matrix, and with the panel folded
        keyClick("c");
        keyClick("3", Qt.ControlModifier);
        tryVerify(() => Math.abs(Rig.value(level) - 0.3) < 1e-3);
    }

    function test_arrows() {
        row(0).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        verify(row(0).activeFocus);
        keyClick(Qt.Key_Down);
        verify(row(1).visualFocus);
        keyClick(Qt.Key_Up);
        verify(row(0).visualFocus);
    }

    // --- Menu

    function test_menu() {
        fill(1);
        openMenu(0);
        compare(texts(menu()), "Recall,Store,Rename,Clear,Learn MIDI to recall,Learn MIDI to store");
        keyClick(Qt.Key_Escape);
        tryCompare(menu(), "visible", false);
        openMenu(1);
        compare(texts(menu()), "Store,Rename,Clear,Learn MIDI to recall,Learn MIDI to store");
        keyClick(Qt.Key_Escape);
        tryCompare(menu(), "visible", false);
        row(0).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Menu);
        tryCompare(menu(), "opened", true);
        keyClick(Qt.Key_Down);
        Mixer.set(level, 0.8);
        keyClick(Qt.Key_Return);
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
    }

    function test_menuGoesWithTheRows() {
        openMenu(1);
        child("panel").toggle();
        tryCompare(menu(), "visible", false);
        child("panel").toggle();
        openMenu(1);
        Rig.setPresent(false);
        tryCompare(menu(), "visible", false);
    }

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

    function test_storeAsks() {
        fill(1);
        Mixer.renameSnapshot(0, "Tracking");
        tryCompare(part(0, "name"), "text", "Tracking");
        Mixer.set(level, 0.6);
        pick(0, "Store");
        verify(row(0).asking);
        compare(part(0, "question").text, "Replace Tracking?");
        compare(part(0, "confirm").text, "Replace");
        compare(part(0, "cancel").text, "Cancel");
        verify(part(0, "cancel").activeFocus); // not what a hasty Enter should do
        mouseClick(part(0, "cancel"));
        verify(!row(0).asking);
        verify(row(0).activeFocus);
        verify(row(0).modified);
        pick(0, "Store");
        mouseClick(part(0, "confirm"));
        verify(!row(0).asking);
        tryCompare(row(0), "modified", false);
        Mixer.set(level, 0.2);
        Mixer.recallSnapshot(0);
        tryVerify(() => Math.abs(Rig.value(level) - 0.6) < 1e-3);
    }

    function test_storeOnAnEmptyOneDoesNot() {
        pick(3, "Store");
        verify(!row(3).asking);
        tryCompare(row(3), "filled", true);
    }

    function test_clearAsks() {
        fill(2);
        Mixer.renameSnapshot(1, "Tracking");
        tryCompare(part(1, "name"), "text", "Tracking");
        pick(1, "Clear");
        compare(part(1, "question").text, "Clear Tracking for all sample rates?");
        compare(part(1, "confirm").text, "Clear");
        keyClick(Qt.Key_Escape);
        verify(!row(1).asking && row(1).filled);
        pick(1, "Clear");
        keyClick(Qt.Key_Backtab);
        verify(part(1, "confirm").visualFocus);
        keyClick(Qt.Key_Return);
        tryCompare(row(1), "filled", false);
        compare(part(1, "name").text, "Snapshot 2");
        verify(row(0).filled);
    }

    // The words that matter are there however long the name is, and all is inside.
    function test_longQuestion_data() {
        return [{ tag: "words", name: "A rather long name for a snapshot of the whole mix with everybody" },
                { tag: "wide", name: "W".repeat(64) }];
    }
    function test_longQuestion(data) {
        fill(1);
        Mixer.renameSnapshot(0, data.name);
        tryVerify(() => part(0, "name").text.startsWith(data.name[0]));
        const next = row(1).y;
        pick(0, "Clear");
        const question = part(0, "question");
        verify(!question.truncated);
        verify(question.text.endsWith("\u2026 for all sample rates?"));
        verify(question.contentWidth <= question.width);
        waitForRendering(main.contentItem, 100);
        verify(question.y + question.height <= part(0, "confirm").mapToItem(row(0), 0, 0).y);
        for (const name of ["question", "confirm", "cancel"]) {
            const item = part(0, name), at = item.mapToItem(row(0), 0, 0);
            verify(at.x >= 0 && at.x + item.width <= row(0).width, name);
            verify(at.y >= 0 && at.y + item.height <= row(0).height, name);
        }
        verify(row(1).y >= row(0).y + row(0).height); // the others make room
        keyClick(Qt.Key_Escape);
        waitForRendering(main.contentItem, 100);
        compare(row(1).y, next);
    }

    // What is asked must be what is done.
    function test_theQuestionGoes_data() {
        return [
            { tag: "focus elsewhere", act: () => mouseClick(control(0, 0, "fader")) },
            { tag: "other question", act: () => pick(1, "Clear") },
            { tag: "folded", act: () => child("panel").toggle() },
            { tag: "other sample rate", act: () => Rig.setDoubleSpeed(true) },
            { tag: "cleared by another", act: () => Mixer.clearSnapshot(0) },
            { tag: "card lost", act: () => Rig.setPresent(false) },
            { tag: "service lost", act: () => Rig.stop() }
        ];
    }
    function test_theQuestionGoes(data) {
        fill(2);
        pick(0, "Store");
        verify(row(0).asking);
        data.act();
        tryVerify(() => !row(0).asking);
    }

    function test_theQuestionWaitsForTheWindow() {
        fill(1);
        pick(0, "Store");
        const other = createTemporaryObject(otherWindow, null);
        other.requestActivate();
        tryCompare(main, "active", false);
        verify(row(0).asking);
    }
    Component {
        id: otherWindow
        Window { width: 100; height: 100; visible: true }
    }

    // In a low window the buttons of the last row come into view.
    function test_theQuestionIsInView() {
        main.height = 400;
        waitForRendering(main.contentItem, 100);
        const panel = child("panel");
        panel.scrollY = 150;
        waitForRendering(main.contentItem, 100);
        pick(7, "Clear");
        const button = part(7, "confirm");
        tryVerify(() => button.mapToItem(panel, 0, button.height).y <= panel.height);
    }

    function test_rename() {
        pick(2, "Rename");
        const field = main.activeFocusItem;
        verify(field instanceof TextInput);
        compare(field.selectedText, "Snapshot 3");
        type("Verse");
        keyClick(Qt.Key_Return);
        tryCompare(part(2, "name"), "text", "Verse");
        verify(row(2).activeFocus && !row(2).filled);
        keyClick(Qt.Key_F2);
        type("no");
        keyClick(Qt.Key_Escape);
        wait(50);
        compare(part(2, "name").text, "Verse");
        verify(part(2, "name").visible && row(2).activeFocus);
        keyClick(Qt.Key_F2);
        keyClick(Qt.Key_Backspace);
        mouseClick(control(0, 0, "fader")); // takes what was typed
        tryCompare(part(2, "name"), "text", "Snapshot 3");
    }

    // --- Undo and redo

    function test_buttons() {
        const undo = child("undo"), redo = child("redo");
        verify(!undo.possible && !redo.possible);
        compare(undo.Accessible.description, "Nothing to undo");
        mouseClick(undo);
        mouseClick(control(0, 0, "mute"));
        tryCompare(undo, "possible", true);
        verify(!redo.possible);
        mousePress(undo); // acts at once
        tryCompare(Mixer, "muteCount", 0);
        mouseRelease(undo);
        tryCompare(redo, "possible", true);
        redo.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryCompare(Mixer, "muteCount", 1);
        // The last one keeps the keyboard's place, and does nothing.
        tryCompare(Mixer, "canRedo", false);
        verify(redo.visualFocus);
        keyClick(Qt.Key_Space);
        wait(50);
        compare(Mixer.muteCount, 1);
        verify(!redo.possible);
        compare(redo.Accessible.description, "Nothing to redo");
    }

    function test_undoKeys() {
        mouseClick(control(0, 0, "mute"));
        keyClick("z", Qt.ControlModifier); // canUndo need not have come yet
        tryCompare(Mixer, "muteCount", 0);
        tryCompare(Mixer, "canRedo", true);
        keyClick("z", Qt.ControlModifier | Qt.ShiftModifier);
        tryCompare(Mixer, "muteCount", 1);
        keyClick("x");
        keyClick("z", Qt.ControlModifier);
        tryCompare(Mixer, "muteCount", 0);
    }

    function test_undoBelongsToTheText() {
        mouseClick(control(0, 0, "mute"));
        tryCompare(Mixer, "canUndo", true);
        strip(0, 4).editName();
        const field = main.activeFocusItem, before = field.text;
        type("ab");
        keyClick("z", Qt.ControlModifier);
        compare(field.text, before);
        keyClick("z", Qt.ControlModifier | Qt.ShiftModifier);
        compare(field.text, "ab");
        for (let i = 0; i < 4; ++i) // more than there is
            keyClick("z", Qt.ControlModifier);
        wait(50);
        compare(Mixer.muteCount, 1);
        keyClick(Qt.Key_Escape);
    }

    function test_undoDuringADrag() {
        const fader = control(0, 0, "fader"), before = Rig.value(level);
        Mixer.set("/input/1/send/1/pan", 0.3);
        mousePress(fader, 20, 60);
        for (let y = 60; y > 20; y -= 10)
            mouseMove(fader, 20, y);
        verify(fader.dragging);
        verify(Mixer.cell(0, 0, 0) !== before);
        keyClick("z", Qt.ControlModifier);
        verify(!fader.dragging);
        tryVerify(() => Rig.value(level) === before); // all of the drag, and no more
        near(Rig.value("/input/1/send/1/pan"), 0.3);
        mouseMove(fader, 20, 50); // the hand is still there
        mouseMove(fader, 20, 40);
        wait(50);
        compare(Rig.value(level), before);
        near(strip(0, 0).strip.level, before);
        mouseRelease(fader, 20, 40);
        keyClick("z", Qt.ControlModifier | Qt.ShiftModifier);
        tryVerify(() => Rig.value(level) !== before);
        mousePress(fader, 20, 60); // and the next drag works
        mouseMove(fader, 20, 50);
        verify(fader.dragging);
        mouseRelease(fader, 20, 50);
    }

    // The hand must not take the recalled mix away again.
    function test_recallDuringADrag() {
        fill(2);
        const fader = control(0, 0, "fader");
        mousePress(fader, 20, 60);
        mouseMove(fader, 20, 40);
        verify(fader.dragging);
        keyClick("1", Qt.ControlModifier);
        verify(!fader.dragging);
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
        mouseMove(fader, 20, 20);
        wait(50);
        near(Rig.value(level), 0.1);
        mouseRelease(fader, 20, 20);
        verify(row(0).active && !row(0).modified);
    }

    // A name that is being typed is no drag.
    function test_recallKeepsWhatIsTyped() {
        fill(2);
        strip(0, 4).editName();
        const field = main.activeFocusItem;
        type("ab");
        keyClick("1", Qt.ControlModifier);
        tryVerify(() => Math.abs(Rig.value(level) - 0.1) < 1e-3);
        verify(field.activeFocus);
        compare(field.text, "ab");
        keyClick(Qt.Key_Return);
        tryVerify(() => strip(0, 4).strip.name === "ab");
    }

    function test_undoDuringADragInTheMatrix() {
        keyClick("x");
        waitForRendering(main.contentItem, 100);
        const cells = child("matrix").cells, matrix = cells.matrix;
        const x = matrix.columnX(4) + 10, y = matrix.rowY(3) + 10, before = Mixer.cell(0, 3, 4);
        mousePress(cells, x, y);
        mouseMove(cells, x, y - 20);
        mouseMove(cells, x, y - 30);
        verify(cells.dragging);
        verify(Mixer.cell(0, 3, 4) !== before);
        keyClick("z", Qt.ControlModifier);
        verify(!cells.dragging);
        tryVerify(() => Mixer.cell(0, 3, 4) === before);
        mouseMove(cells, x, y - 40);
        wait(50);
        compare(Mixer.cell(0, 3, 4), before);
        mouseRelease(cells, x, y - 40);
    }
}
