// SPDX-License-Identifier: GPL-2.0-or-later
// Nothing that moves, hides or reuses strips may change a level.
import QtQuick
import QtTest
import Hdspmixer
import Rig

StripScene {
    id: scene

    StripCase {
        mixer: scene.mixer

        function test_typedLevelGoesToTheMixItWasTypedIn() {
            mouseClick(control(0, 2, "level"));
            type("0");
            mouseClick(control(2, 4, "fader"));
            compare(Mixer.selectedPair, 2);
            compare(Mixer.cell(0, 2, 0) + Mixer.cell(0, 2, 1), 1);
            compare(Mixer.cell(0, 2, 4) + Mixer.cell(0, 2, 5), 0);
        }

        function test_typingIsNotOverwritten() {
            mouseClick(control(0, 2, "level"));
            type("-1");
            Mixer.set("/input/3/send/1/level", 0.5); // by somebody else
            type("2");
            keyClick(Qt.Key_Return);
            compare(control(0, 2, "level").text, "-12.0");
            const name = control(0, 2, "name");
            name.edit();
            type("Ki");
            Mixer.rename(0, 2, "other");
            type("ck");
            keyClick(Qt.Key_Return);
            compare(name.text, "Kick");
        }

        // What the user typed counts, also if it is what was there when the field opened.
        function test_typedWhatItWas_data() {
            return [
                { tag: "Enter", leave: () => keyClick(Qt.Key_Return) },
                { tag: "Tab", leave: () => keyClick(Qt.Key_Tab) },
                { tag: "click", leave: () => mouseClick(control(0, 6, "mute")) }
            ];
        }
        function test_typedWhatItWas(data) {
            Mixer.set("/input/3/send/1/level", 1);
            const field = control(0, 2, "level");
            for (const typed of [true, false]) {
                compare(field.text, "0.0");
                tryVerify(() => Rig.value("/input/3/send/1/level") === 1);
                mouseClick(field);
                if (typed)
                    type("0.0");
                Rig.set("/input/3/send/1/level", 0.5); // somebody else
                tryCompare(field, "text", "-6.0");
                data.leave();
                verify(!field.editing);
                compare(field.text, typed ? "0.0" : "-6.0");
            }
        }

        function test_dragWhileTheStripMoves_data() {
            return [
                { tag: "row above folds", folds: true },
                { tag: "row above unfolds", folds: true, folded: true },
                { tag: "scrolled down", height: 480, scrollY: 100 }
            ];
        }
        function test_dragWhileTheStripMoves(data) {
            Mixer.set("/playback/1/send/1/level", 0.3);
            mixer.height = data.height ?? 1000;
            if (data.folded)
                mixer.toggleRow(0);
            wait(250);
            const fader = control(1, 0, "fader"), at = center(fader);
            pressAt(at);
            moveTo(at, 0, 1);
            const before = fader.shownPosition;
            if (data.folds)
                mixer.toggleRow(0);
            else
                mixer.scrollY = data.scrollY;
            wait(250);
            moveTo(at, 0, 2);
            verify(fader.dragging);
            near(fader.shownPosition, before, 0.02);
            releaseAt(at, 0, 2);
        }

        function test_panWhileTheStripMoves() {
            mixer.width = 900;
            const pan = control(1, 4, "pan"), at = center(pan);
            pressAt(at);
            moveTo(at, 1, 0);
            const before = pan.shownValue;
            mixer.scrollX = 60;
            moveTo(at, 2, 0);
            near(pan.shownValue, before, 0.05);
            releaseAt(at, 2, 0);
        }

        function test_poolingEndsADrag() {
            mixer.width = 420;
            mixer.rows[1].list.cacheBuffer = 0; // or none is pooled
            const fader = control(1, 2, "fader"), at = center(fader);
            pressAt(at);
            moveTo(at, 0, -10);
            verify(fader.dragging);
            wait(50);
            const before = levels();
            mixer.scrollX = mixer.maxScrollX;
            tryVerify(() => pair(1, 1) === null);
            mixer.rows[1].list.cacheBuffer = 10000;
            verify(!fader.dragging);
            moveTo(at, 0, -60);
            releaseAt(at, 0, -60);
            wait(50);
            compare(levels(), before);
        }

        // Rows stay in line with the scroll position when strips change their size.
        function test_resizingWhileScrolled() {
            for (const width of [420, 900, 1240, 700]) {
                mixer.width = width;
                mixer.scrollX = mixer.maxScrollX / 2;
                wait(30);
                mixer.width = 1700 + width / 4;
                wait(30);
                mixer.width = width;
                mixer.scrollX = 20;
                wait(30);
                for (const row of [0, 1, 2])
                    compare(pair(row, 0).mapToItem(mixer, 0, 0).x, mixer.labelWidth - 20);
            }
        }

        // A field that is mostly out of view comes into view to be typed in.
        function test_typingInAHalfHiddenField() {
            mixer.width = 700;
            wait(50);
            const right = mixer.labelWidth + mixer.viewWidth;
            const step = mixer.pairWidth + Theme.pairGap, index = Math.floor(mixer.viewWidth / step);
            const level = control(1, 2 * index, "level");
            mixer.scrollX = Math.max(0, level.mapToItem(mixer, 0, 0).x + 8 - right);
            wait(50);
            if (level.mapToItem(mixer, 0, 0).x > right - 3)
                skip("no such place");
            mouseClick(level, 2, 8);
            type("-3");
            wait(50);
            keyClick(Qt.Key_Return);
            verify(inView(level));
            compare(level.text, "-3.0");
        }

        // The click that closes the menu does nothing else.
        function test_closingTheMenuIsAllAClickDoes_data() {
            return [{ tag: "mute", name: "mute" }, { tag: "fader", name: "fader" }, { tag: "link", name: "link" }, { tag: "header", name: "rowHeader" }];
        }
        function test_closingTheMenuIsAllAClickDoes(data) {
            mouseClick(control(0, 2, "name"), 10, 5, Qt.RightButton);
            wait(50);
            const item = data.name === "link" ? findChild(pair(1, 6), "link")
                       : data.name === "rowHeader" ? findChild(mixer.rows[1], "rowHeader") : control(1, 12, data.name);
            Mixer.set("/playback/13/send/1/level", 0.5);
            const at = center(item), before = levels();
            const state = () => [strip(1, 12).strip.muted, pair(1, 6).joined, mixer.rows[1].expanded].join();
            const was = state();
            pressAt(at);
            moveTo(at, 0, 1);
            moveTo(at, 0, 20);
            releaseAt(at, 0, 20);
            compare(levels(), before);
            compare(state(), was);
            mouseClick(control(1, 20, "name")); // the menu is closed now
            verify(control(1, 20, "name").activeFocus);
            mouseClick(control(0, 2, "name"), 10, 5, Qt.RightButton);
            wait(50);
            mouseClick(mixer, at.x, at.y);
            compare(state(), was);
            if (data.name !== "fader") {
                wait(50);
                mouseClick(mixer, at.x, at.y);
                verify(state() !== was);
            }
        }

        function test_menuActsOnItsChannel_data() {
            return [
                { tag: "scrolled", act: () => mixer.scrollX = mixer.maxScrollX },
                { tag: "scrolled a little", act: () => mixer.scrollX = 40 },
                { tag: "other mix", act: () => Mixer.selectedPair = 3 },
                { tag: "folded", act: () => mixer.toggleRow(0) },
                { tag: "joined", act: () => Mixer.set("/input/3/link", 1) }
            ];
        }
        function test_menuActsOnItsChannel(data) {
            for (const downs of [1, 2]) { // reset, rename
                mixer.width = 420;
                mixer.scrollX = 0;
                Mixer.selectedPair = 0;
                mixer.rows[0].expanded = true;
                Mixer.set("/input/3/link", 0);
                wait(250);
                // Where the keys do no harm once the menu is closed
                control(2, 0, "select").forceActiveFocus(Qt.TabFocusReason);
                mouseClick(control(0, 2, "name"), 10, 5, Qt.RightButton);
                wait(50);
                const before = levels();
                data.act();
                wait(50);
                for (let i = 0; i < downs; ++i)
                    keyClick(Qt.Key_Down);
                keyClick(Qt.Key_Return);
                type("x");
                keyClick(Qt.Key_Escape);
                compare(levels(), before);
                for (let ch = 0; ch < 26; ++ch)
                    compare(Mixer.pairName(0, ch).indexOf("x"), -1);
            }
        }

        // The first click closes the menu, the second then meets a strip.
        function test_doubleClickInTheMenu() {
            const solos = () => [0, 1, 2, 3, 4, 5].map(ch => [strip(1, ch).strip.muted, strip(1, ch).strip.soloed].join()).join();
            const before = solos();
            for (const name of ["mute", "solo"]) {
                Mixer.set("/playback/3/send/1/level", 0.5);
                const at = center(control(1, 2, name));
                // Beside the link button, which has a menu of its own
                mouseClick(mixer, at.x - 10, at.y - 21, Qt.RightButton);
                tryCompare(mixer.stripMenu, "opened", true);
                wait(50);
                mouseDoubleClickSequence(mixer, at.x, at.y); // on "Reset"
                compare(Mixer.cell(1, 2, 0), 1);
                compare(solos(), before);
                wait(450);
            }
        }

        // Scrolled away or folded, a half-typed level is given up.
        function test_typedLevelIsGivenUp_data() {
            return [
                { tag: "scrolled", act: () => mixer.scrollX = mixer.maxScrollX },
                { tag: "folded", act: () => mixer.toggleRow(1) },
                { tag: "card lost", act: () => { Rig.setPresent(false); tryCompare(mixer, "enabled", false); }, end: () => Rig.setPresent(true) }
            ];
        }
        function test_typedLevelIsGivenUp(data) {
            mixer.width = 420;
            mixer.enabled = Qt.binding(() => Mixer.connected && Mixer.cardPresent);
            wait(50);
            mouseClick(control(1, 1, "level"));
            type("-3");
            const before = levels();
            data.act();
            wait(50);
            if (data.end) {
                data.end();
                tryCompare(mixer, "enabled", true);
                wait(100);
            }
            keyClick(Qt.Key_Return);
            compare(levels(), before);
            mixer.enabled = true;
        }

        // The first click unfolds the row, the second then meets a strip.
        function test_doubleClickOnAFoldedRow_data() {
            const all = [];
            for (const name of ["mute", "solo", "name"])
                for (const y of [6, 14, 22])
                    all.push({ tag: name + " " + y, name: name, y: y });
            return all;
        }
        function test_doubleClickOnAFoldedRow(data) {
            const at = center(control(0, 6, data.name));
            mixer.toggleRow(0);
            wait(250);
            const before = levels();
            mouseDoubleClickSequence(mixer, at.x, data.y);
            verify(mixer.rows[0].expanded);
            compare(levels(), before);
            verify(!strip(0, 6).strip.muted && !strip(0, 6).strip.soloed);
            verify(!control(0, 6, "name").editing);
        }

        // Quick, but not a double-click.
        function test_quickClicksOnTwoFoldedRows() {
            mixer.toggleRow(0);
            mixer.toggleRow(1);
            wait(250);
            const header = row => findChild(mixer.rows[row], "rowHeader");
            mouseClick(header(1), 600, 14);
            wait(200);
            mouseClick(header(0), 600, 14);
            verify(mixer.rows[0].expanded && mixer.rows[1].expanded);
        }
        function test_dragSoonAfterUnfolding() {
            Mixer.set("/playback/7/send/1/level", 0.5);
            mixer.toggleRow(0);
            wait(250);
            mouseClick(findChild(mixer.rows[0], "rowHeader"), 600, 14);
            wait(300);
            const fader = control(1, 6, "fader"), before = fader.position;
            drag(fader, 40);
            verify(fader.position < before);
        }

        function test_scrollingTurnsNothing_data() {
            return [{ tag: "sideways", width: 420 }, { tag: "down", height: 480 }];
        }
        function test_scrollingTurnsNothing(data) {
            mixer.width = data.width ?? 1700;
            mixer.height = data.height ?? 1000;
            wait(450);
            const header = findChild(mixer.rows[1], "rowHeader"), before = levels();
            const pans = () => mixer.rows[1].list.itemAtIndex(0)?.stripOf(0).strip.pan;
            const pan = pans();
            mouseWheel(header, 5, 50, 0, -120);
            verify(mixer.scrollX + mixer.scrollY > 0);
            for (let i = 0; i < 40; ++i) { // up and down again, over whatever comes
                mouseWheel(mixer, 60 + 7 * i, 100 + 8 * i, 0, i < 20 ? -120 : 120);
                wait(20);
            }
            compare(levels(), before);
            compare(pans(), pan);
        }

        function test_otherLayout() {
            const fader = control(1, 0, "fader"), at = center(fader);
            pressAt(at);
            moveTo(at, 0, 10);
            verify(fader.dragging);
            wait(50);
            Rig.setDoubleSpeed(true);
            tryCompare(Mixer.inputs, "count", 14);
            tryVerify(() => pair(0, 6) && !pair(0, 7));
            verify(pair(0, 0).width > 200);
            for (let row = 0; row < 3; ++row)
                for (let ch = 0; ch < 14; ++ch)
                    verify(!control(row, ch, "fader").dragging);
            const before = levels();
            moveTo(at, 0, 60);
            releaseAt(at, 0, 60);
            wait(50);
            compare(levels(), before);
            Rig.setDoubleSpeed(false);
            tryCompare(Mixer.inputs, "count", 26);
        }
    }
}
