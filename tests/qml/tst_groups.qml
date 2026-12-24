// SPDX-License-Identifier: GPL-2.0-or-later
// Groups of faders, mutes and solos: the grid in the control panel, and the strips' menu.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    name: "Groups"

    function cell(kind, number) { return child(kind + "Group" + number); }
    function marked(row, channel) { return findChild(strip(row, channel), "groupMark").visible; }
    function menu() { return mixer().stripMenu; }
    function openMenu(row, channel) {
        mouseClick(control(row, channel, "name"), 10, 5, Qt.RightButton);
        tryCompare(menu(), "opened", true);
        waitForRendering(main.contentItem, 100);
    }
    function closeMenu() {
        keyClick(Qt.Key_Escape);
        tryCompare(menu(), "visible", false);
    }
    // Of one of the menu's rows of four
    function choice(text, number) { return findChild(entry(menu(), text), "choice" + number); }
    function chosen(text) { return [1, 2, 3, 4].filter(n => choice(text, n).on).join(); }

    // --- Grid

    function test_switches_data() {
        return [{ tag: "fader", names: "Faders" }, { tag: "mute", names: "Mutes" }, { tag: "solo", names: "Solos" }];
    }
    function test_switches(data) {
        for (let n = 1; n <= 4; ++n) {
            const button = cell(data.tag, n), path = "/group/" + data.tag + "/" + n;
            compare(button.text, String(n));
            const before = data.tag !== "mute"; // those of mutes mute
            compare(button.on, before);
            mousePress(button); // acts at once
            compare(button.on, !before);
            mouseRelease(button);
            tryVerify(() => Rig.value(path) === Number(!before));
            button.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            compare(button.on, before);
            tryVerify(() => Rig.value(path) === Number(before));
        }
        compare(cell(data.tag, 2).Accessible.name, data.names + " 2");
        Rig.set("/group/" + data.tag + "/3", data.tag === "mute" ? 1 : 0);
        tryCompare(cell(data.tag, 3), "on", data.tag === "mute");
    }

    function test_muteGroup() {
        const framed = channel => findChild(control(0, channel, "mute"), "groupMuted").visible;
        const look = channel => [control(0, channel, "mute").on, framed(channel), strip(0, channel).audible].join();
        for (const channel of [2, 3])
            Mixer.setGroupMember("mute", 0, 0, channel, true);
        tryCompare(cell("mute", 1), "filled", true);
        compare(cell("mute", 1).tip, "Mute this group");
        // One of them alone
        mouseClick(control(0, 3, "mute"));
        compare(look(3), "true,false,false");
        compare(look(2), "false,false,true");
        // All of them
        mouseClick(cell("mute", 1));
        compare(look(2), "false,true,false");
        compare(look(3), "true,false,false");
        compare(look(4), "false,false,true");
        compare(control(0, 2, "mute").tip, "Muted by mute group 1");
        compare(control(0, 4, "mute").tip, "");
        tryVerify(() => Rig.value("/group/mute/1") === 1);
        compare(Rig.value("/input/3/mute"), 0);
        // The master switch counts for them, too.
        compare(cell("mute", 1).onColor, Theme.mute);
        Mixer.set("/master/mute", 0);
        compare(look(2), "false,true,true");
        compare(cell("mute", 1).onColor, Theme.muteIdle);
        Mixer.set("/master/mute", 1);
        wait(300); // no double-click
        mouseClick(cell("mute", 1));
        compare(look(2), "false,false,true");
        compare(look(3), "true,false,false");
    }

    function test_emptyOnesAreDim() {
        for (const kind of ["fader", "mute", "solo"])
            for (let n = 1; n <= 4; ++n)
                verify(!cell(kind, n).filled);
        const look = button => [button.contentItem.color, button.background.color, button.opacity].join();
        compare(look(cell("mute", 2)), look(cell("mute", 3)));
        Mixer.setGroupMember("mute", 1, 0, 3, true);
        tryCompare(cell("mute", 2), "filled", true);
        verify(!cell("mute", 1).filled && !cell("fader", 2).filled);
        tryVerify(() => look(cell("mute", 2)) !== look(cell("mute", 3)));
        Mixer.setGroupMember("mute", 1, 0, 3, false);
        tryCompare(cell("mute", 2), "filled", false);
    }

    function test_highlight() {
        Mixer.setGroupMember("fader", 0, 0, 2, true);
        Mixer.setGroupMember("fader", 0, 2, 5, true);
        Mixer.setGroupMember("solo", 0, 1, 4, true);
        tryCompare(cell("solo", 1), "filled", true);
        const all = () => {
            const channels = [];
            for (const row of [0, 1, 2])
                for (let ch = 0; ch < 12; ++ch)
                    if (marked(row, ch))
                        channels.push(row + "/" + ch);
            return channels.join(" ");
        };
        compare(all(), "");
        mouseMove(cell("fader", 1), 5, 5);
        compare(all(), "0/2 2/5");
        mouseMove(cell("solo", 1), 5, 5);
        compare(all(), "1/4");
        mouseMove(main.contentItem, 5, 5);
        compare(all(), "");
        cell("fader", 1).forceActiveFocus(Qt.TabFocusReason);
        compare(all(), "0/2 2/5");
        mouseMove(cell("solo", 1), 5, 5); // the pointer first
        compare(all(), "1/4");
        mouseMove(main.contentItem, 5, 5);
        compare(all(), "0/2 2/5");
        // It is not left behind.
        child("panel").toggle();
        compare(all(), "");
        child("panel").toggle();
        waitForRendering(main.contentItem, 100);
        mouseMove(cell("fader", 1), 5, 5); // as a hand does before it clicks
        mouseClick(cell("fader", 1), 5, 5);
        compare(all(), "0/2 2/5");
        mouseMove(main.contentItem, 5, 5);
        compare(all(), "");
    }

    function test_highlightInTheMatrix() {
        Mixer.setGroupMember("fader", 0, 0, 2, true);
        Mixer.setGroupMember("fader", 0, 1, 1, true);
        Mixer.setGroupMember("fader", 0, 2, 5, true);
        tryVerify(() => strip(2, 5).strip.faderGroups === 1);
        keyClick("x");
        const matrix = child("matrix");
        const marks = () => [matrix.rowHeader(2), matrix.rowHeader(matrix.cells.matrix.inputRows + 1), matrix.columnHeader(5), matrix.rowHeader(3)]
            .map(header => findChild(header, "groupMark").visible).join();
        compare(marks(), "false,false,false,false");
        mouseMove(cell("fader", 1), 5, 5);
        compare(marks(), "true,true,true,false");
    }

    // --- Menu

    function test_menu() {
        openMenu(2, 3);
        verify(entry(menu(), "Fader group"));
        verify(!entry(menu(), "Mute group") && !entry(menu(), "Solo group"));
        closeMenu();
        for (const row of [0, 1]) {
            openMenu(row, 3);
            for (const text of ["Fader group", "Mute group", "Solo group"])
                compare(chosen(text), "");
            closeMenu();
        }
    }

    function test_menuSetsGroups() {
        openMenu(0, 3);
        mouseClick(choice("Fader group", 2));
        tryVerify(() => strip(0, 3).strip.faderGroups === 2);
        verify(menu().opened); // for more of them
        mouseClick(choice("Fader group", 4));
        mouseClick(choice("Mute group", 1));
        mouseClick(choice("Solo group", 3));
        tryVerify(() => chosen("Solo group") === "3");
        compare(chosen("Fader group"), "2,4");
        compare(chosen("Mute group"), "1");
        verify(choice("Fader group", 2).text.includes("\u2713"));
        verify(!choice("Fader group", 1).text.includes("\u2713"));
        verify(choice("Fader group", 2).Accessible.checked);
        compare(choice("Fader group", 2).Accessible.name, "Fader group 2");
        mouseClick(choice("Fader group", 2));
        tryVerify(() => chosen("Fader group") === "4");
        closeMenu();
        compare(strip(0, 2).strip.faderGroups, 0);
        openMenu(0, 2);
        compare(chosen("Fader group"), "");
        closeMenu();
    }

    // Beside the four there is nothing to press.
    function test_menuStaysOpen() {
        openMenu(0, 3);
        mouseClick(entry(menu(), "Fader group"), 20, 16);
        wait(50);
        verify(menu().opened);
        compare(strip(0, 3).strip.faderGroups, 0);
        closeMenu();
    }

    function test_menuByKeyboard() {
        control(0, 3, "fader").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Menu);
        tryCompare(menu(), "opened", true);
        const line = entry(menu(), "Fader group");
        for (let i = 0; i < 6 && !line.highlighted; ++i)
            keyClick(Qt.Key_Down);
        verify(line.highlighted);
        compare(line.at, 0);
        keyClick(Qt.Key_Left);
        compare(line.at, 0);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Space);
        tryVerify(() => chosen("Fader group") === "2");
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Return);
        tryVerify(() => chosen("Fader group") === "2,4");
        verify(menu().opened);
        keyClick(Qt.Key_Down);
        verify(entry(menu(), "Mute group").highlighted);
        keyClick(Qt.Key_Space);
        tryVerify(() => chosen("Mute group") !== "");
        closeMenu();
        verify(control(0, 3, "fader").activeFocus);
    }

    function test_linkedPair() {
        Mixer.set("/input/3/link", 1);
        openMenu(0, 2);
        mouseClick(choice("Fader group", 1));
        tryVerify(() => chosen("Fader group") === "1");
        compare(strip(0, 2).partner.faderGroups, 1);
        verify(!marked(0, 2));
        closeMenu();
        mouseMove(cell("fader", 1), 5, 5);
        verify(marked(0, 2));
        // Of a pair that was linked later, one may be in it. It counts for both.
        Mixer.set("/input/3/link", 0);
        Mixer.setGroupMember("fader", 0, 0, 2, false);
        tryVerify(() => strip(0, 2).strip.faderGroups === 0);
        Mixer.set("/input/3/link", 1);
        openMenu(0, 2);
        compare(chosen("Fader group"), "1");
        mouseClick(choice("Fader group", 1));
        tryVerify(() => chosen("Fader group") === "");
        compare(strip(0, 2).partner.faderGroups, 0);
        closeMenu();
    }

    // --- The panel around them

    function test_talkWithoutPhones() {
        Mixer.setRole(0, "main");
        Mixer.setTalkInput(1);
        tryCompare(Mixer, "talkInput", 1);
        waitForRendering(main.contentItem, 100);
        const talk = child("talk"), hint = child("talkHint"), below = child("dimLevel");
        const y = below.mapToItem(main.contentItem, 0, 0).y;
        verify(hint.visible);
        compare(hint.text, "Set phones to talk to");
        verify(!hint.truncated && hint.y + hint.height <= talk.height);
        compare(talk.Accessible.description, hint.text);
        Mixer.setRole(2, "phones3");
        tryVerify(() => !hint.visible);
        compare(talk.Accessible.description, "");
        waitForRendering(main.contentItem, 100);
        compare(below.mapToItem(main.contentItem, 0, 0).y, y);
    }

    // All sections fit into a common small window.
    function test_noScrollingAt720() {
        main.width = 1280;
        main.height = 720;
        Mixer.setRole(0, "main");
        Mixer.setRole(1, "speakerB");
        Mixer.setTalkInput(1);
        tryCompare(Mixer, "talkInput", 1);
        waitForRendering(main.contentItem, 100);
        compare(child("panel").maxScroll, 0);
    }
}
