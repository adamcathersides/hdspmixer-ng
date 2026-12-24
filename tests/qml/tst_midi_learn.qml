// SPDX-License-Identifier: GPL-2.0-or-later
// Learning a knob or button with a right-click, and what the window says about it.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    name: "MidiLearn"

    readonly property string box: "Knob box: MIDI 1"

    function bar() { return child("learnBar"); }
    function said() { return findChild(bar(), "learnText").text; }
    function menuOf(name) { return areaOf(child(name)).menu; }
    function areaOf(item) {
        for (const c of item.children)
            if (c instanceof LearnArea)
                return c;
        return null;
    }
    function openStripMenu(row, channel, name) {
        mouseClick(control(row, channel, name), 8, 5, Qt.RightButton);
        tryCompare(mixer().stripMenu, "opened", true);
    }
    // With the panel's controls
    function assignMain() {
        Mixer.setRole(0, "main");
        Mixer.setRole(1, "speakerB");
        Mixer.setTalkInput(1);
        tryCompare(Mixer, "talkInput", 1);
        tryVerify(() => child("talk").visible && child("speakerB").visible);
        waitForRendering(main.contentItem, 200);
    }
    function learn(path) {
        Mixer.learn(path);
        tryVerify(() => Rig.learning() === path);
        tryVerify(() => bar().learning);
    }

    // --- The menus

    function test_stripMenu_data() {
        return [
            { tag: "fader", row: 0, channel: 2, part: "fader", path: "/input/3/send/2/level", name: "Vox, mix to ADAT1 3+4" },
            { tag: "name", row: 0, channel: 2, part: "name", path: "/input/3/send/2/level", name: "Vox, mix to ADAT1 3+4" },
            { tag: "pan", row: 0, channel: 2, part: "pan", path: "/input/3/send/2/pan", name: "Pan of Vox, mix to ADAT1 3+4" },
            { tag: "mute", row: 0, channel: 2, part: "mute", path: "/input/3/mute", name: "Mute Vox" },
            { tag: "solo", row: 1, channel: 2, part: "solo", path: "/playback/3/solo", name: "Solo Playback ADAT1 3" },
            { tag: "output fader", row: 2, channel: 2, part: "fader", path: "/output/3/level", name: "Output ADAT1 3" }
        ];
    }
    // Nothing moves, whatever is clicked.
    function test_stripMenu(data) {
        Mixer.selectedPair = 1;
        Mixer.rename(0, 2, "Vox");
        wait(50);
        const writes = Rig.cardWrites(), value = Rig.value(data.path);
        openStripMenu(data.row, data.channel, data.part);
        choose(mixer().stripMenu, "Learn MIDI for the " + (data.part === "name" ? "fader" : data.part));
        tryVerify(() => Rig.learning() === data.path);
        tryVerify(() => said().includes(data.name), 1000, said());
        Rig.move(7);
        tryCompare(Mixer.midi, "learnState", "learned");
        compare(Rig.value(data.path), value);
        compare(Rig.cardWrites(), writes);
        // And it can be taken away in the same place.
        openStripMenu(data.row, data.channel, data.part);
        choose(mixer().stripMenu, "Remove CC 7 (" + box + ")");
        tryVerify(() => Rig.mappings().length === 0);
        tryCompare(bar(), "visible", false);
    }

    function test_menuKey_data() { return [{ tag: "pan" }, { tag: "mute" }, { tag: "fader" }]; }
    function test_menuKey(data) {
        control(0, 0, data.tag).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        tryCompare(mixer().stripMenu, "opened", true);
        verify(entry(mixer().stripMenu, "Learn MIDI for the " + data.tag));
        keyClick(Qt.Key_Escape);
        tryCompare(mixer().stripMenu, "visible", false);
    }

    // The first strip of a linked pair is learned, and the knobs of both are shown.
    function test_linkedPair() {
        learn("/input/4/mute");
        Rig.move(9, "note");
        tryCompare(Mixer.midi, "learnState", "learned");
        Mixer.set("/input/3/link", 1);
        tryVerify(() => strip(0, 2).stereo);
        openStripMenu(0, 2, "mute");
        verify(entry(mixer().stripMenu, "Remove Note 9 (" + box + ")"));
        choose(mixer().stripMenu, "Learn MIDI for the mute");
        tryVerify(() => Rig.learning() === "/input/3/mute");
    }

    function test_panelButtons_data() {
        return [{ tag: "dim", path: "/master/dim" }, { tag: "mono", path: "/master/mono" },
                { tag: "speakerB", path: "/master/speakerB" }, { tag: "talk", path: "/talkback/on" }];
    }
    function test_panelButtons(data) {
        assignMain();
        const button = child(data.tag), writes = Rig.cardWrites();
        for (const byKey of [false, true]) {
            if (byKey) {
                button.forceActiveFocus(Qt.TabFocusReason);
                keyClick(Qt.Key_F10, Qt.ShiftModifier);
            } else {
                mousePress(button, 10, 10, Qt.RightButton);
                compare(Mixer.talkback, false);
                mouseRelease(button, 10, 10, Qt.RightButton);
            }
            tryVerify(() => menuOf(data.tag)?.opened);
            choose(menuOf(data.tag), "Learn MIDI");
            tryVerify(() => Rig.learning() === data.path);
            tryVerify(() => bar().learning);
            keyClick(Qt.Key_Escape);
            tryVerify(() => Rig.learning() === "");
        }
        compare(Rig.value(data.path), 0);
        compare(Rig.cardWrites(), writes);
        // The left button does what it always did.
        mousePress(button, 10, 10);
        tryVerify(() => Rig.value(data.path) === 1);
        mouseRelease(button, 10, 10);
    }

    function test_otherControls_data() {
        return [{ tag: "dimLevel", path: "/master/dimLevel" }, { tag: "talkLevel", path: "/talkback/level" },
                { tag: "muteMaster", path: "/master/mute" }, { tag: "soloMaster", path: "/master/solo" },
                { tag: "faderGroup2", path: "/group/fader/2" }, { tag: "muteGroup1", path: "/group/mute/1" },
                { tag: "undo", path: "/undo" }, { tag: "redo", path: "/redo" },
                { tag: "link", path: "/input/1/link", what: "Learn MIDI for the link" }];
    }
    function test_otherControls(data) {
        assignMain();
        const item = data.tag === "link" ? findChild(pair(0, 0), "link") : child(data.tag);
        const before = Rig.value(data.path), history = Mixer.canUndo, writes = Rig.cardWrites();
        mouseClick(item, 8, 8, Qt.RightButton);
        // The menu is in the area over the control, wherever that is declared.
        const areas = [item, item.parent, item.parent.parent].reduce((all, over) => all.concat(Array.from(over.children)), [])
            .filter(c => c instanceof LearnArea && c.menu?.visible);
        compare(areas.length, 1);
        choose(areas[0].menu, data.what ?? "Learn MIDI");
        tryVerify(() => Rig.learning() === data.path);
        Rig.move(7);
        tryCompare(Mixer.midi, "learnState", "learned");
        compare(Rig.value(data.path), before);
        compare(Mixer.canUndo, history);
        compare(Rig.cardWrites(), writes);
        item.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        tryCompare(areas[0].menu, "opened", true);
        choose(areas[0].menu, "Remove CC 7 (" + box + ")");
        tryVerify(() => Rig.mappings().length === 0);
    }

    function test_snapshots() {
        const row = child("snapshot2"), menu = child("snapshots").menu;
        mouseClick(row, 40, 10, Qt.RightButton);
        choose(menu, "Learn MIDI to recall");
        tryVerify(() => Rig.learning() === "/snapshot/2/recall");
        tryVerify(() => said() === "Press a button to assign Recall snapshot 2.");
        Rig.move(61, "note");
        tryCompare(Mixer.midi, "learnState", "learned");
        mouseClick(row, 40, 10, Qt.RightButton);
        choose(menu, "Learn MIDI to store");
        tryVerify(() => Rig.learning() === "/snapshot/2/store");
        Mixer.renameSnapshot(1, "Chorus");
        tryVerify(() => said() === "Press a button to assign Store snapshot 2, Chorus.", 1000, said());
        verify(!row.filled);
    }

    function test_matrix() {
        Mixer.set("/playback/3/link", 1);
        main.showMatrix(true);
        waitForRendering(main.contentItem);
        const cells = child("matrix").cells, matrix = cells.matrix, writes = Rig.cardWrites();
        const row = matrix.inputRows + 3, x = matrix.columnX(3) + 10, y = matrix.rowY(1) + 10;
        mouseClick(matrix, x, y, Qt.RightButton);
        choose(cells.menu, "Learn MIDI for the fader");
        tryVerify(() => Rig.learning() === "/input/2/send/2/level");
        Rig.move(7);
        cells.focusRow = row; // the second of a linked pair
        cells.focusColumn = 0;
        cells.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Menu);
        choose(cells.menu, "Learn MIDI for the fader");
        tryVerify(() => Rig.learning() === "/playback/3/send/1/level");
        keyClick(Qt.Key_Escape);
        tryVerify(() => Rig.learning() === "");
        compare(Rig.cardWrites(), writes);
        verify(!cells.dragging && !cells.editing);
    }

    function test_waitingMark() {
        const mark = findChild(control(0, 0, "fader"), "waitingMark"), other = findChild(control(0, 1, "fader"), "waitingMark");
        verify(!mark.visible);
        Rig.waits("/input/1/send/1/level", 0.25);
        tryCompare(mark, "visible", true);
        const low = mark.y;
        verify(!other.visible);
        Rig.waits("/input/1/send/1/level", 0.75);
        tryVerify(() => mark.y < low);
        Mixer.selectedPair = 1; // another mix, another fader
        verify(!mark.visible);
        Mixer.selectedPair = 0;
        Mixer.set("/input/1/link", 1);
        Rig.waits("/input/2/send/1/level", 0.5); // moves both
        tryCompare(mark, "visible", true);
        tryCompare(mark, "visible", false, 3000);
    }

    // The second click of a double-click in the menu does not open the microphone.
    function test_doubleClickInTheMenu() {
        assignMain();
        const talk = child("talk");
        mouseClick(talk, talk.width / 2, 0, Qt.RightButton);
        tryVerify(() => menuOf("talk")?.opened);
        waitForRendering(main.contentItem, 100);
        const at = entry(menuOf("talk"), "Learn MIDI").mapToItem(main.contentItem, 20, 10);
        mouseClick(main.contentItem, at.x, at.y);
        mousePress(main.contentItem, at.x, at.y);
        compare(Mixer.talkback, false);
        mouseRelease(main.contentItem, at.x, at.y);
    }

    function test_problems() {
        const menu = mixer().stripMenu;
        Rig.setMidiDevices([], "MIDI is not available on this system.");
        tryVerify(() => Mixer.midi.problem !== "");
        openStripMenu(0, 0, "fader");
        const offer = entry(menu, "Learn MIDI for the fader");
        verify(!offer.enabled);
        compare(offer.note, "MIDI is not available on this system.");
        compare(offer.Accessible.description, offer.note);
        keyClick(Qt.Key_Escape);
        tryCompare(menu, "visible", false);
        // A bad file is no reason not to learn.
        Rig.setMidiDevices([box], "The file was damaged.");
        tryVerify(() => Mixer.midi.anyPresent);
        openStripMenu(0, 0, "fader");
        verify(entry(menu, "Learn MIDI for the fader").enabled);
        keyClick(Qt.Key_Escape);
    }

    // --- The bar

    function test_words() {
        Mixer.set("/input/1/send/1/level", 0.5);
        tryVerify(() => Rig.value("/input/1/send/1/level") === 0.5);
        learn("/input/1/send/1/level");
        compare(said(), "Turn a knob in both directions, or move a fader, to assign ADAT1 1, mix to ADAT1 1+2.");
        compare(bar().Accessible.name, said());
        Rig.move(7);
        tryVerify(() => said() === "CC 7 of " + box + " is assigned to ADAT1 1, mix to ADAT1 1+2. Move to -6.0 dB to pick up.", 1000, said());
        verify(!child("learnOnly").visible);
        learn("/talkback/on");
        compare(said(), "Press and release a button to assign Talk.");
        Rig.setMidiDevices([]);
        tryVerify(() => said() === "Press and release a button to assign Talk. No MIDI device is connected.");
        Rig.learnTimesOut();
        tryVerify(() => said() === "No MIDI input received. Talk was not assigned.");
        Mixer.midi.dismiss();
        tryCompare(bar(), "visible", false);
        // An endless knob has nothing to take over.
        learn("/output/1/level");
        Rig.move(8, "cc", { encoder: "offset" });
        tryVerify(() => said() === "CC 8 of " + box + " is assigned to Output ADAT1 1.", 1000, said());
        Rig.learnElsewhere();
        Mixer.learn("/master/dim");
        tryVerify(() => said().startsWith("MIDI Learn is active in another window"));
    }

    function test_onlyThisOne() {
        learn("/master/dim");
        Rig.move(7);
        learn("/undo");
        Rig.move(7);
        tryVerify(() => said() === "CC 7 of " + box + " is assigned to Undo. Also assigned to Dim.", 1000, said());
        const button = child("learnOnly");
        verify(button.visible);
        // By keyboard; the bar stays for as long as that is there.
        button.forceActiveFocus(Qt.TabFocusReason);
        verify(!findChild(bar(), "learnTimer").running);
        keyClick(Qt.Key_Return);
        tryVerify(() => Rig.mappings().length === 1);
        compare(Rig.mappings()[0].target, "/undo");
        tryVerify(() => !said().includes("Also"));
        Mixer.midi.dismiss();
        tryCompare(bar(), "visible", false);
        verify(mixer().activeFocus);
    }

    function test_waiting() {
        Mixer.set("/input/1/send/1/level", 0.5);
        tryVerify(() => Rig.value("/input/1/send/1/level") === 0.5);
        Rig.waits("/input/1/send/1/level", Levels.toPosition(0.1, 2));
        tryVerify(() => said() === "Controller position for ADAT1 1, mix to ADAT1 1+2: -20.0 dB. Move to -6.0 dB to pick up.", 1000, said());
        Rig.waits("/input/1/send/1/pan", 0.1);
        tryVerify(() => said() === "Controller position for Pan of ADAT1 1, mix to ADAT1 1+2: 80% left. Move to 100% left to pick up.", 1000, said());
        Rig.waits("/output/1/level", 0);
        tryVerify(() => said().endsWith(": off. Move to 0.0 dB to pick up."), 1000, said());
        Rig.waits("/input/3/send/1/level", 0.5);
        tryVerify(() => said().endsWith("Move to minimum to pick up."), 1000, said());
        tryCompare(bar(), "visible", false, 3000);
    }

    // --- Every way out

    function test_escape_data() { return [{ tag: "mixer" }, { tag: "settings" }, { tag: "typing" }, { tag: "matrix" }]; }
    // And it does nothing else.
    function test_escape(data) {
        const name = control(0, 0, "name");
        if (data.tag === "settings")
            child("settingsPage").show();
        else if (data.tag === "typing")
            name.edit();
        else if (data.tag === "matrix")
            main.showMatrix(true);
        learn("/master/dim");
        keyClick(Qt.Key_Escape);
        tryVerify(() => Rig.learning() === "");
        tryCompare(bar(), "visible", false);
        compare(child("settingsPage").open, data.tag === "settings");
        compare(name.editing, data.tag === "typing");
        keyClick(Qt.Key_Escape); // is for them again
        compare(child("settingsPage").open, false);
        compare(name.editing, false);
    }

    function test_cancelButton() {
        learn("/master/dim");
        mouseClick(child("learnCancel"));
        tryVerify(() => Rig.learning() === "");
        tryCompare(bar(), "visible", false);
    }

    function test_layoutAndConnection() {
        learn("/master/dim");
        Rig.setDoubleSpeed(true);
        tryCompare(bar(), "visible", false);
        compare(Rig.learning(), "");
        tryCompare(Mixer, "sampleSpeed", "double");
        learn("/master/dim");
        Rig.stop();
        tryCompare(bar(), "visible", false);
    }

    // --- The hand on the screen comes first.

    function test_dragAgainstAKnob() {
        const path = "/input/1/send/1/level", fader = control(0, 0, "fader");
        mousePress(fader, fader.width / 2, fader.height / 2);
        mouseMove(fader, fader.width / 2, fader.height / 2 - 40);
        const at = Mixer.cell(0, 0, 0);
        tryVerify(() => Rig.value(path) > 0);
        Rig.set(path, 0.01);
        wait(100);
        compare(Mixer.cell(0, 0, 0), at);
        mouseRelease(fader, fader.width / 2, fader.height / 2 - 40);
        tryVerify(() => Math.abs(Rig.shown(path) - 0.01) < 1e-6);
    }

    // --- Sizes and themes

    function test_fits_data() {
        return ["dark", "light", "contrast", "classic", "solarizedDark", "solarizedLight"].map(name => ({ tag: name }));
    }
    function test_fits(data) {
        Look.theme = data.tag;
        main.width = 640;
        main.height = 720;
        Mixer.rename(0, 0, "A rather long name for one microphone, as people do have them");
        learn("/input/1/send/1/level");
        Rig.move(7);
        learn("/input/1/send/2/level");
        Rig.move(7);
        tryVerify(() => said().includes("Also"));
        waitForRendering(main.contentItem, 200);
        const words = findChild(bar(), "learnText"), button = child("learnOnly");
        verify(words.contentHeight <= bar().height && !words.truncated);
        verify(button.mapToItem(bar(), button.width, 0).x <= bar().width);
        main.width = 1280;
        openStripMenu(2, 0, "fader");
        const menu = mixer().stripMenu;
        waitForRendering(main.contentItem, 100);
        verify(menu.contentItem.contentHeight <= menu.contentItem.height + 0.5);
        verify(menu.contentItem.mapToItem(main.contentItem, 0, menu.contentItem.height).y <= main.height);
        Look.theme = "dark";
    }
}
