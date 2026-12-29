// SPDX-License-Identifier: GPL-2.0-or-later
// Where the keyboard is, and where it goes.
import QtQuick
import QtTest
import Hdspmixer
import Rig

StripScene {
    id: scene

    StripCase {
        mixer: scene.mixer

        function test_arrows() {
            control(0, 0, "fader").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Right);
            focused(0, 1, "fader");
            keyClick(Qt.Key_Right);
            focused(0, 2, "fader");
            keyClick(Qt.Key_Down, Qt.ControlModifier);
            const position = focused(1, 2, "fader").position;
            keyClick(Qt.Key_Up);
            verify(control(1, 2, "fader").position > position);
            control(1, 2, "level").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Down);
            focused(1, 2, "mute");
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Down);
            focused(2, 2, "select");
            keyClick(Qt.Key_Up);
            focused(1, 2, "solo");
            keyClick(Qt.Key_Space);
            verify(strip(1, 2).strip.soloed);
        }

        function test_arrowsOverLinkedPairsAndPastTheEdge() {
            mixer.width = 900;
            Mixer.set("/input/3/link", 1);
            control(0, 1, "fader").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Right);
            focused(0, 2, "fader");
            keyClick(Qt.Key_Right);
            focused(0, 4, "fader");
            for (let i = 5; i < 26; ++i)
                keyClick(Qt.Key_Right);
            focused(0, 25, "fader");
            compare(mixer.scrollX, mixer.maxScrollX);
            keyClick(Qt.Key_Right);
            focused(0, 25, "fader");
        }

        // Tab goes through one strip, the arrows to the others.
        function test_arrowsAndTabReachEverything_data() {
            return [{ tag: "fresh" }, { tag: "after another layout", again: true }];
        }
        function test_arrowsAndTabReachEverything(data) {
            mixer.width = 900;
            if (data.again) {
                mixer.scrollX = 300;
                Rig.setDoubleSpeed(true);
                tryCompare(Mixer.inputs, "count", 14);
                wait(50);
                Rig.setDoubleSpeed(false);
                tryCompare(Mixer.inputs, "count", 26);
                awaitStrips(26);
                mixer.scrollX = 0;
                wait(100);
            }
            const seen = new Set();
            control(0, 0, "name").forceActiveFocus(Qt.TabFocusReason);
            for (let channel = 0; channel < 26; ++channel) {
                for (const name of ["name", "pan", "fader", "level", "mute", "solo"]) {
                    const item = focused(0, channel, name);
                    verify(item.visualFocus);
                    verify(item.Accessible.name !== "");
                    seen.add(item.Accessible.name);
                    keyClick(Qt.Key_Tab);
                }
                compare(mixer.focusItem, findChild(pair(0, channel >> 1), "link"));
                seen.add(mixer.focusItem.Accessible.name);
                keyClick(Qt.Key_Tab);
                compare(mixer.focusItem.objectName, "rowHeader"); // of the playbacks
                keyClick(Qt.Key_Tab, Qt.ShiftModifier);
                control(0, channel, "name").forceActiveFocus(Qt.TabFocusReason);
                keyClick(Qt.Key_Right);
            }
            compare(seen.size, 26 * 6 + 13);
        }

        // Each row knows where the keyboard was in it.
        function test_tabComesBackToTheStrip() {
            mixer.width = 900;
            control(1, 20, "solo").forceActiveFocus(Qt.TabFocusReason);
            control(0, 5, "solo").forceActiveFocus(Qt.TabFocusReason);
            for (let i = 0; i < 3; ++i) // the link, the header
                keyClick(Qt.Key_Tab);
            focused(1, 20, "name");
            tryVerify(() => inView(control(1, 20, "name")));
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            compare(mixer.focusItem, findChild(pair(0, 2), "link"));
        }

        // The strip where it was is no longer there, or part of another one.
        function test_tabWhenTheStripIsGone() {
            control(1, 21, "fader").forceActiveFocus(Qt.TabFocusReason);
            control(0, 5, "solo").forceActiveFocus(Qt.TabFocusReason);
            Mixer.set("/playback/21/link", 1);
            tryVerify(() => pair(1, 10).joined);
            for (let i = 0; i < 3; ++i)
                keyClick(Qt.Key_Tab);
            focused(1, 20, "name");
            control(0, 5, "solo").forceActiveFocus(Qt.TabFocusReason);
            Rig.setDoubleSpeed(true);
            tryCompare(Mixer.playbacks, "count", 14);
            wait(50);
            control(0, 5, "solo").forceActiveFocus(Qt.TabFocusReason);
            for (let i = 0; i < 3; ++i)
                keyClick(Qt.Key_Tab);
            focused(1, 13, "name");
        }

        function test_focusStaysWithItsChannel() {
            mixer.width = 420;
            for (const name of ["fader", "pan", "mute"]) {
                mixer.scrollX = 0;
                tryVerify(() => pair(1, 1) !== null);
                control(1, 2, name).forceActiveFocus(Qt.MouseFocusReason);
                const before = levels();
                for (let x = 0; x <= mixer.maxScrollX; x += 50) {
                    mixer.scrollX = x;
                    wait(1);
                }
                keyClick(Qt.Key_PageUp);
                keyClick(Qt.Key_Home);
                keyClick(Qt.Key_Space);
                compare(levels(), before);
                for (let ch = 0; ch < 26; ++ch)
                    verify(!Rig.value("/playback/" + (ch + 1) + "/mute"));
            }
            // An arrow goes back to where it was.
            keyClick(Qt.Key_Right);
            focused(1, 2, "mute");
        }

        // It is there still, but out of view.
        function test_noKeysForWhatIsScrolledAway() {
            mixer.width = 900;
            control(1, 0, "fader").forceActiveFocus(Qt.TabFocusReason);
            wait(50);
            const before = levels();
            mixer.scrollX = 130;
            wait(50);
            keyClick(Qt.Key_PageDown);
            compare(levels(), before);
        }

        // One that stays in view keeps the focus.
        function test_resizingKeepsTheFocus() {
            mouseClick(control(0, 2, "fader"));
            mixer.height = 700;
            mixer.width = 1200;
            wait(50);
            mixer.toggleRow(1);
            wait(300);
            verify(control(0, 2, "fader").activeFocus);
            mouseClick(control(0, 3, "level"));
            type("-3");
            mixer.width = 1000;
            mixer.toggleRow(1);
            wait(300);
            type("0");
            keyClick(Qt.Key_Return);
            compare(control(0, 3, "level").text, "-30.0");
        }

        // M, or an arrow, goes to the first fader if the keyboard was in no strip yet.
        function test_firstFocusIsTheFader() {
            mixer.lastFocus = null;
            findChild(mixer.rows[2], "rowHeader").forceActiveFocus(Qt.TabFocusReason);
            mixer.focusFirst();
            focused(0, 0, "fader");
        }

        // M, or an arrow, goes to where the keyboard was last.
        function test_backToTheLastFocus() {
            mixer.width = 700;
            mouseClick(control(1, 2, "fader"));
            mixer.scrollX = mixer.maxScrollX;
            wait(50);
            mouseClick(control(0, 24, "fader"));
            const header = findChild(mixer.rows[2], "rowHeader");
            header.forceActiveFocus(Qt.TabFocusReason);
            mixer.focusFirst();
            focused(0, 24, "fader");
            findChild(pair(1, 11), "link").forceActiveFocus(Qt.TabFocusReason);
            header.forceActiveFocus(Qt.TabFocusReason);
            mixer.focusFirst();
            focused(1, 22, "level"); // beside the link button
        }

        function test_foldingTakesTheFocus() {
            control(1, 2, "fader").forceActiveFocus(Qt.TabFocusReason);
            const before = levels();
            mixer.toggleRow(1);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_PageDown);
            compare(levels(), before);
            mixer.toggleRow(1);
            control(1, 0, "fader").forceActiveFocus(Qt.TabFocusReason);
            mixer.toggleRow(1);
            verify(findChild(mixer.rows[1], "rowHeader").visualFocus);
            keyClick(Qt.Key_Return);
            verify(mixer.rows[1].expanded);
            // Not even when called
            const position = control(0, 0, "fader").position;
            mixer.toggleRow(0);
            control(0, 0, "fader").step(3);
            compare(control(0, 0, "fader").position, position);
        }

        // The buttons of the outputs go when all strips show the same mix.
        function test_hidingTakesTheFocus() {
            Mixer.perStrip = true;
            const button = control(1, 2, "outputs");
            for (const key of [Qt.Key_Return, Qt.Key_Space]) {
                Mixer.perStrip = true;
                button.forceActiveFocus(Qt.TabFocusReason);
                verify(button.activeFocus);
                Mixer.perStrip = false;
                keyClick(key); // at once
                verify(!mixer.outputMenu.visible);
            }
            Mixer.perStrip = true;
            button.forceActiveFocus(Qt.TabFocusReason);
            Mixer.perStrip = false;
            tryVerify(() => !button.activeFocus); // without a key
            keyClick(Qt.Key_Up);
            focused(1, 2, "solo"); // the nearest to where it was
        }
        // One that is only behind the matrix keeps it.
        function test_hidingTheMixerKeepsTheFocus() {
            const fader = control(1, 2, "fader");
            fader.forceActiveFocus(Qt.TabFocusReason);
            mixer.visible = false;
            mixer.height = 900;
            wait(50);
            mixer.visible = true;
            wait(50);
            verify(fader.focus);
        }

        function test_heldEnterClicksOnce_data() {
            return [{ tag: "Return", key: Qt.Key_Return }, { tag: "Enter", key: Qt.Key_Enter }];
        }
        function test_heldEnterClicksOnce(data) {
            const hold = () => {
                keyPress(data.key);
                for (let i = 0; i < 3; ++i)
                    Rig.repeatKey(data.key, "\r");
                keyRelease(data.key);
            };
            const link = findChild(pair(1, 1), "link");
            link.forceActiveFocus(Qt.TabFocusReason);
            hold();
            compare(Rig.shown("/playback/3/link"), 1);
            const header = findChild(mixer.rows[0], "rowHeader");
            header.forceActiveFocus(Qt.TabFocusReason);
            hold();
            verify(!mixer.rows[0].expanded);
            let clicks = 0;
            Mixer.perStrip = true;
            const button = control(1, 4, "outputs"), count = () => ++clicks;
            button.clicked.connect(count);
            button.forceActiveFocus(Qt.TabFocusReason);
            hold();
            button.clicked.disconnect(count);
            mixer.closeMenus();
            compare(clicks, 1);
            // Nor does it choose from the menu that it opened.
            tryCompare(mixer.outputMenu, "visible", false);
            const outputs = Mixer.stripOutputs;
            button.forceActiveFocus(Qt.TabFocusReason);
            keyPress(data.key);
            tryCompare(mixer.outputMenu, "opened", true);
            Rig.repeatKey(data.key, "\r");
            keyRelease(data.key);
            const open = mixer.outputMenu.visible;
            mixer.closeMenus();
            Mixer.perStrip = false;
            verify(open);
            compare(Mixer.stripOutputs, outputs);
        }

        function test_joiningTakesTheFocusAlong() {
            control(1, 1, "fader").forceActiveFocus(Qt.TabFocusReason);
            Mixer.set("/playback/1/link", 1);
            focused(1, 0, "fader");
            Mixer.set("/playback/1/link", 0);
            focused(1, 0, "fader");
            // Typed for one channel, so not for both.
            mouseClick(control(1, 1, "level"));
            type("-20");
            const before = levels();
            Mixer.set("/playback/1/link", 1);
            keyClick(Qt.Key_Return);
            compare(levels(), before);
        }
    }
}
