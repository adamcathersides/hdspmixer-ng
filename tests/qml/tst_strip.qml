// SPDX-License-Identifier: GPL-2.0-or-later
// What the controls of a strip do.
import QtQuick
import QtTest
import Hdspmixer
import Rig

StripScene {
    id: scene

    StripCase {
        mixer: scene.mixer

        function test_faderSetsTheService() {
            const fader = control(1, 1, "fader");
            const before = fader.position;
            drag(fader, 40);
            near(fader.position, before - 40 / fader.travel);
            tryVerify(() => Math.abs(Rig.value("/playback/2/send/1/level") - strip(1, 1).strip.level) < 1e-9);
            compare(Rig.value("/playback/2/send/2/level"), 0);
        }

        // The end of an edit belongs to the path it began with.
        function test_mixSelectedInMidDrag() {
            const fader = control(1, 0, "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            const level = Mixer.cell(1, 0, 0);
            Mixer.selectedPair = 1;
            mouseMove(fader, 10, 70);
            verify(Mixer.cell(1, 0, 0) < level);
            compare(Mixer.cell(1, 0, 2), 0);
            mouseRelease(fader, 10, 70);
            Mixer.selectedPair = 0;
            const now = Mixer.cell(1, 0, 0);
            wait(50);
            compare(Mixer.cell(1, 0, 0), now);
        }

        function test_muteAndSolo() {
            const zone = control(0, 1, "fader").parent;
            compare(zone.opacity, 1);
            mousePress(control(0, 1, "mute")); // acts at once
            verify(strip(0, 1).strip.muted);
            tryVerify(() => zone.opacity < 0.5);
            mouseRelease(control(0, 1, "mute"));
            verify(strip(0, 1).strip.muted);
            tryVerify(() => Rig.value("/input/2/mute") === 1);
        }

        // Two quick clicks are two, not one and a double-click.
        function test_quickMutes() {
            const mute = control(0, 4, "mute");
            mouseDoubleClickSequence(mute);
            verify(!strip(0, 4).strip.muted);
            mouseClick(mute);
            verify(strip(0, 4).strip.muted);
        }

        function test_soloDimsTheOthers() {
            mouseClick(control(0, 1, "solo"));
            tryVerify(() => control(1, 7, "fader").parent.opacity < 0.5);
            compare(control(0, 1, "fader").parent.opacity, 1);
            compare(control(2, 1, "fader").parent.opacity, 1);
        }

        function test_clickingAnOutputSelectsItsPair() {
            mouseClick(control(2, 5, "meter"));
            compare(Mixer.selectedPair, 2);
            verify(pair(2, 2).selected && !pair(2, 0).selected);
            tryVerify(() => Qt.colorEqual(pair(0, 0).accent, Theme.hue(2)));
            compare(pair(2, 0).accent, Theme.hue(0));
            // With the keyboard
            control(2, 6, "select").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            compare(Mixer.selectedPair, 3);
        }

        function test_linkedPairIsOneStrip_data() {
            return [{ tag: "inputs", row: 0 }, { tag: "playbacks", row: 1 }, { tag: "outputs", row: 2 }];
        }
        function test_linkedPairIsOneStrip(data) {
            const p = pair(data.row, 1), width = p.width, x = p.x;
            const link = findChild(p, "link");
            const at = link.mapToItem(null, 0, 0);
            verify(link.visible && link.width >= 16);
            mouseClick(link);
            verify(p.joined);
            compare([p.x, p.width], [x, width]);
            const left = findChild(p, "left"), right = findChild(p, "right");
            compare(left.width, width);
            verify(!right.visible);
            verify(control(data.row, 2, "partnerMeter").visible);
            compare(control(data.row, 2, "partnerMeter").index, right.strip.meterIndex);
            compare(link.mapToItem(null, 0, 0), at); // where it was

            const fader = control(data.row, 2, "fader");
            drag(fader, 30);
            compare(right.strip.position, left.strip.position);
            if (data.row < 2) {
                mouseClick(control(data.row, 2, "mute"));
                verify(right.strip.muted && left.strip.muted);
            }
            const path = "/" + ["input", "playback", "output"][data.row] + "/4/link";
            tryVerify(() => Rig.value(path) === 1);

            mouseClick(link);
            verify(!p.joined && right.visible);
            compare(left.width, right.x - 1);
            tryVerify(() => Rig.value(path) === 0);
        }

        function test_linkedStripIsCentred_data() {
            return [{ tag: "narrow", width: 900 }, { tag: "1920", width: 1920 }, { tag: "wide", width: 3440 }];
        }
        function test_linkedStripIsCentred(data) {
            mixer.width = data.width;
            Mixer.set("/playback/1/send/1/level", Levels.parse("-10.5", 2));
            const link = findChild(pair(1, 0), "link");
            mouseClick(link);
            const s = strip(1, 0), get = name => findChild(s, name);
            const fader = get("fader"), meter = get("meter"), partner = get("partnerMeter"), level = get("level");
            near(fader.x, s.width - partner.x - partner.width, 1.01);
            near(level.x + level.width / 2, fader.x + fader.width / 2, 1.01);
            verify(meter.x - fader.x - fader.width < 28);
            verify(!level.truncated);
            verify(level.x + level.width <= link.x + 3);
            verify(meter.x >= link.x + link.width - 3);
        }

        // At the smallest width.
        function test_namesShrinkBeforeTheyAreCut() {
            mixer.width = 900;
            compare(strip(2, 0).width, 56);
            for (const [ch, name] of [[0, "Phones 1 L"], [1, "Phones 1 R"], [2, "A"], [3, "Phones 2 R"]]) {
                Mixer.rename(2, ch, name);
                verify(!control(2, ch, "name").truncated);
            }
            for (const ch of [0, 2]) // alike in a pair
                compare(control(2, ch, "name").textSize, control(2, ch + 1, "name").textSize);
            compare(control(2, 5, "name").textSize, 13);
            Mixer.rename(2, 0, "Headphones in the hall L");
            verify(control(2, 0, "name").truncated);
        }

        function test_linkedName() {
            mouseClick(findChild(pair(2, 0), "link"));
            const name = control(2, 0, "name");
            compare(name.text, Mixer.pairName(2, 0));
            mouseDoubleClickSequence(name);
            for (const c of "Main")
                keyClick(c);
            keyClick(Qt.Key_Return);
            compare(name.text, "Main");
            compare(pair(2, 0).stripOf(0).partner.name, "Main R");
            mouseClick(findChild(pair(2, 0), "link"));
            compare(control(2, 0, "name").text, "Main L");
            compare(control(2, 1, "name").text, "Main R");
        }

        function test_linkedWidth() {
            mouseClick(findChild(pair(1, 0), "link"));
            const pan = control(1, 0, "pan");
            compare(pan.text, "Width 100%");
            const x = pan.width - 4; // the partner's marker
            mousePress(pan, x, 6);
            mouseMove(pan, x - 20, 6);
            mouseRelease(pan, x - 20, 6);
            near(strip(1, 0).strip.pan, 20 / (pan.width - 7));
            near(strip(1, 0).partner.pan, 1 - 20 / (pan.width - 7));
        }

        // Somebody else links a pair while a fader next to it is moved.
        function test_linkingDisturbsNoDrag() {
            mixer.width = 900;
            mixer.scrollX = 20;
            const fader = control(1, 1, "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            const y = findChild(fader, "handle").y;
            for (const linked of [1, 0]) {
                for (const path of ["/playback/3/link", "/playback/5/link", "/input/1/link"])
                    Mixer.set(path, linked);
                verify(fader.dragging);
                compare(findChild(fader, "handle").y, y);
                compare(mixer.scrollX, 20);
                for (const row of mixer.rows)
                    compare(row.list.contentX - row.list.originX, 20);
            }
            mouseMove(fader, 10, 70);
            near(findChild(fader, "handle").y, y + 10, 0.01);
            mouseRelease(fader, 10, 70);
        }

        // Its own pair: the first strip stays under the hand, the second one is
        // gone, and with it the edit.
        function test_linkingTheDraggedPair_data() {
            return [{ tag: "first", channel: 0, stays: true }, { tag: "second", channel: 1, stays: false }];
        }
        function test_linkingTheDraggedPair(data) {
            const fader = control(1, data.channel, "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            const y = findChild(fader, "handle").y;
            Mixer.set("/playback/1/link", 1);
            compare(fader.dragging, data.stays);
            mouseMove(fader, 10, 70);
            if (data.stays)
                near(findChild(fader, "handle").y, y + 10, 0.01);
            mouseRelease(fader, 10, 70);
            compare(strip(1, 0).strip.position, strip(1, 0).partner.position);
        }

        function test_rowsScrollTogether() {
            mixer.width = 900;
            verify(mixer.maxScrollX > 0);
            compare(mixer.maxScrollY, 0);
            Rig.set("/playback/5/send/1/level", 0.5);
            const fader = control(1, 4, "fader"), scale = control(2, 2, "level");
            tryVerify(() => fader.position > 0);
            const position = fader.position;
            tryCompare(fader, "wheelAdjusts", true);
            mouseWheel(scale, 5, 5, 0, -120); // nothing there uses the wheel
            const x = mixer.scrollX;
            // A fader that gets under the pointer while scrolling stays. At once, or a
            // busy machine lets the pause end before.
            mouseWheel(fader, 10, 50, 0, -120);
            compare(fader.position, position);
            verify(x > 0);
            verify(mixer.scrollX > x);
            for (const row of mixer.rows)
                compare(row.list.contentX - row.list.originX, mixer.scrollX);
            // The pause of 350 ms, and up to a slow frame more, but no longer.
            tryCompare(fader, "wheelAdjusts", true, 1000);
            mouseWheel(fader, 10, 50, 0, 120);
            verify(fader.position > position);
        }

        // What the wheel turns until it rests is one level, whatever comes under the pointer.
        function test_changesUnderATurningWheel_data() {
            return [
                { tag: "another mix", change: () => Mixer.selectedPair = 1 },
                { tag: "scrolled", change: () => mixer.scrollX = 2 * (mixer.pairWidth + Theme.pairGap) },
                { tag: "linked", change: () => Mixer.set("/playback/1/link", 1) },
                { tag: "per-strip outputs", change: () => Mixer.perStrip = true, first: () => Mixer.selectedPair = 1 },
                { tag: "another output", change: () => Mixer.showPair(1, 0, 1), first: () => Mixer.perStrip = true },
                { tag: "a row folded", change: () => mixer.toggleRow(0) }
            ];
        }
        function test_changesUnderATurningWheel(data) {
            mixer.width = 900;
            for (const ch of [1, 2, 5, 6])
                for (const pair of [1, 2])
                    Mixer.set("/playback/" + ch + "/send/" + pair + "/level", 0.5);
            data.first?.();
            const at = center(control(1, 0, "fader"));
            const turn = () => mouseWheel(mixer, at.x, at.y, 0, 120);
            tryCompare(control(1, 0, "fader"), "wheelAdjusts", true);
            let before = levels();
            turn();
            verify(levels() !== before);
            data.change();
            before = levels();
            wait(50); // until the strips are in their new places
            for (let i = 0; i < 12; ++i) { // for longer than a row takes to fold
                turn();
                wait(20);
            }
            const after = levels();
            const rested = control(1, 0, "fader");
            tryCompare(rested, "wheelAdjusts", true, 1000);
            mixer.scrollX = 0;
            tryCompare(rested, "wheelAdjusts", true, 1000);
            const p = center(rested);
            mouseWheel(mixer, p.x, p.y, 0, 120);
            const last = levels();
            cleanupPerStrip();
            verify(after === before, "changed a level");
            verify(last !== before);
        }
        // Without one, the next turn counts at once.
        function test_wheelAfterSelectingAMix() {
            Mixer.set("/playback/1/send/2/level", 0.5);
            Mixer.selectedPair = 1;
            mouseWheel(control(1, 0, "fader"), 10, 50, 0, 120);
            verify(Rig.shown("/playback/1/send/2/level") > 0.5);
        }

        function test_smallWindowScrollsDown() {
            mixer.height = 480;
            verify(mixer.maxScrollY > 0);
            verify(control(0, 0, "fader").travel >= 90);
            verify(control(2, 0, "fader").travel >= 90);
            control(0, 0, "fader").forceActiveFocus(Qt.TabFocusReason);
            control(2, 0, "fader").forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => mixer.scrollY > mixer.maxScrollY - 10);
        }

        function test_foldedRows() {
            const height = mixer.rows[1].height;
            mouseClick(findChild(mixer.rows[0], "rowHeader"));
            verify(!mixer.rows[0].expanded);
            tryCompare(mixer.rows[0], "height", 28);
            tryVerify(() => mixer.rows[1].height > height + 50);
            wait(500); // or it is the rest of a double-click
            mouseClick(findChild(mixer.rows[0], "rowHeader"));
            verify(mixer.rows[0].expanded);
            tryCompare(mixer.rows[1], "height", height);
        }

        function test_contextMenu() {
            const fader = control(0, 2, "fader");
            mouseClick(fader, 10, 60, Qt.RightButton);
            compare(fader.position, 0);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Return);
            near(strip(0, 2).strip.level, 1);

            wait(100);
            mouseClick(control(0, 2, "name"), 10, 5, Qt.RightButton);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Return);
            tryCompare(control(0, 2, "name"), "editing", true);
            keyClick("x");
            keyClick(Qt.Key_Return);
            compare(strip(0, 2).strip.name, "x");
        }

        function test_overIsClearedByAClick() {
            Mixer.metersWanted = true;
            Mixer.set("/playback/1/send/1/level", 2);
            Mixer.set("/playback/2/send/1/level", 2);
            Mixer.set("/playback/3/send/1/level", 2);
            tryCompare(Mixer.meters, "anyOver", true, 10000);
            Mixer.metersWanted = false;
            Mixer.set("/playback/1/send/1/level", 0);
            wait(50);
            mouseClick(control(0, 0, "meter"));
            compare(Mixer.meters.anyOver, false);
        }

        // A strip that is off in this mix but plays in others says where.
        function route(pairs) {
            Mixer.selectedPair = 5;
            Mixer.set("/playback/3/link", 1);
            for (let pair = 1; pair <= 13; ++pair)
                Mixer.set("/playback/3/send/" + pair + "/level", pairs.includes(pair - 1) ? 1 : 0);
        }
        function test_routeMark() {
            route([]);
            const mark = control(1, 2, "routeMark"), fader = control(1, 2, "fader");
            verify(!mark.visible);
            route([0]);
            verify(mark.visible);
            compare(mark.text, "\u2192 " + Mixer.pairNames[0]);
            const at = mark.mapToItem(fader, 0, 0);
            verify(at.x >= 0 && at.x + mark.width <= fader.width && at.y >= 0);
            route([0, 2, 3]);
            compare(mark.text, "\u2192 3 outputs");
            for (const pair of [0, 2, 3])
                verify(mark.tip.includes(Mixer.pairNames[pair]));
            route([0, 5]); // this mix has it
            verify(!mark.visible);
            verify(!control(2, 2, "routeMark").visible);
        }
        // The second click must not land on the fader, which it would set to 0 dB.
        function test_routeMarkClicked_data() {
            return [{ tag: "once", twice: false }, { tag: "twice", twice: true }];
        }
        function test_routeMarkClicked(data) {
            route([1]);
            Mixer.set("/playback/3/send/2/level", 0.25);
            const mark = control(1, 2, "routeMark"), before = levels();
            if (data.twice)
                mouseDoubleClickSequence(mark);
            else
                mouseClick(mark);
            compare(Mixer.selectedPair, 1);
            compare(strip(1, 2).strip.level, 0.25);
            compare(mark.shown, false);
            compare(levels(), before);
            tryVerify(() => !mark.visible); // the fader is free again
        }
        function test_routeMarkByKeyboard() {
            route([1]);
            const mark = control(1, 2, "routeMark"), pan = control(1, 2, "pan");
            verify(Qt.colorEqual(findChild(mark, "routeHue").color, Theme.hue(1)));
            pan.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Tab);
            verify(!mark.activeFocus); // Tab leaves it out
            pan.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Down);
            verify(mark.activeFocus && mark.visualFocus);
            keyClick(Qt.Key_Return);
            compare(Mixer.selectedPair, 1);
            verify(control(1, 2, "fader").activeFocus);
        }
        function test_routeMarkOnANarrowStrip() {
            mixer.width = 900;
            route([0]);
            Mixer.set("/playback/3/link", 0);
            const mark = control(1, 2, "routeMark");
            verify(mark.visible);
            compare(mark.text, "\u2192");
            verify(mark.tip.includes(Mixer.pairNames[0]));
        }

        // With an output for each strip
        function perStrip() {
            Mixer.perStrip = true;
            Mixer.stripOutputs = [];
            Mixer.showPair(1, 2, 0);
            Mixer.showPair(1, 4, 5);
            waitForRendering(mixer);
        }
        function cleanupPerStrip() {
            Mixer.perStrip = false;
            Mixer.stripOutputs = [];
        }
        function test_perStripFaders() {
            verify(!control(1, 2, "outputs").visible);
            const mute = control(1, 2, "mute"), y = mute.y;
            perStrip();
            verify(mute.y < y);
            verify(!control(2, 2, "outputs").visible);
            compare(control(1, 2, "outputs").text, Mixer.pairNames[0]);
            compare(control(1, 4, "outputs").text, Mixer.pairNames[5]);
            tryVerify(() => Qt.colorEqual(strip(1, 4).accent, Theme.hue(5)));
            Mixer.set("/playback/3/send/1/level", 1);
            const before = Mixer.cell(1, 4, 0);
            drag(control(1, 2, "fader"), 40);
            verify(Mixer.cell(1, 2, 0) + Mixer.cell(1, 2, 1) < 1);
            Mixer.set("/playback/5/send/6/level", 1);
            drag(control(1, 4, "fader"), 40);
            tryVerify(() => Rig.value("/playback/5/send/6/level") < 1);
            compare(Mixer.cell(1, 4, 0), before);
            // An output at the bottom changes nothing but the light.
            const fader = control(1, 4, "fader").position;
            mouseClick(control(2, 10, "meter"));
            compare(Mixer.selectedPair, 5);
            verify(control(1, 4, "outputs").lit && !control(1, 2, "outputs").lit);
            compare(control(1, 4, "fader").position, fader);
            cleanupPerStrip();
            compare(mute.y, y);
        }
        function test_perStripMenu() {
            perStrip();
            Mixer.set("/playback/3/send/3/level", 0.5);
            Mixer.set("/playback/3/send/4/level", 0);
            const menu = mixer.outputMenu, before = levels();
            mouseClick(control(1, 2, "outputs"));
            tryCompare(menu, "opened", true);
            compare(menu.count, Mixer.pairNames.length);
            compare(menu.itemAt(2).text, Mixer.pairNames[2]);
            verify(menu.itemAt(2).chosen && !menu.itemAt(3).chosen);
            verify(menu.itemAt(0).strong && !menu.itemAt(2).strong);
            // They follow the levels, whoever changes those.
            Mixer.set("/playback/3/send/4/level", 1);
            compare(menu.itemAt(3).chosen, true);
            tryVerify(() => Rig.value("/playback/3/send/4/level") === 1);
            Rig.set("/playback/3/send/4/level", 0);
            tryCompare(menu.itemAt(3), "chosen", false);
            waitForRendering(mixer, 100);
            mouseClick(menu.itemAt(2));
            tryCompare(menu, "visible", false);
            compare(strip(1, 2).strip.pair, 2);
            compare(strip(1, 2).strip.level, 0.5);
            compare(levels(), before);

            // With the keyboard
            control(1, 2, "solo").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Down);
            focused(1, 2, "outputs");
            keyClick(Qt.Key_Return);
            tryCompare(menu, "opened", true);
            keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Return);
            tryCompare(menu, "visible", false);
            compare(strip(1, 2).strip.pair, 3);
            compare(levels(), before);
            cleanupPerStrip();
        }
        // It has 32 pairs, more than fit.
        function test_perStripMenuOfAMadiCard() {
            Rig.stop();
            tryCompare(Mixer, "connected", false);
            Rig.startMadi();
            tryCompare(Mixer, "connected", true);
            tryCompare(Mixer.outputs, "count", 64);
            Mixer.perStrip = true;
            tryVerify(() => strip(1, 2) !== null);
            waitForRendering(mixer);
            const menu = mixer.outputMenu;
            mouseClick(control(1, 2, "outputs"));
            tryCompare(menu, "opened", true);
            compare(menu.count, 32);
            tryVerify(() => menu.contentItem.contentHeight > menu.contentItem.height); // Qt 6.8 lays it out a little later
            const top = menu.contentItem.mapToItem(scene, 0, 0).y;
            verify(top >= 0 && top + menu.contentItem.height <= scene.height);
            for (let i = menu.currentIndex; i < 31; ++i)
                keyClick(Qt.Key_Down);
            const last = menu.itemAt(31);
            tryVerify(() => last.mapToItem(menu.contentItem, 0, last.height).y <= menu.contentItem.height + 1);
            keyClick(Qt.Key_Return);
            tryCompare(menu, "visible", false);
            compare(strip(1, 2).strip.pair, 31);
            cleanupPerStrip();
        }
        function test_perStripRouteMark() {
            perStrip();
            for (let pair = 1; pair <= 13; ++pair)
                Mixer.set("/playback/3/send/" + pair + "/level", pair === 9 ? 1 : 0);
            const mark = control(1, 2, "routeMark");
            verify(mark.visible);
            mouseClick(mark);
            compare(strip(1, 2).strip.pair, 8);
            compare(Mixer.selectedPair, 0);
            cleanupPerStrip();
        }
        function test_perStripKeepsRoom() {
            perStrip();
            mixer.height = 400; // much too low
            waitForRendering(mixer);
            verify(control(1, 2, "fader").travel >= 80);
            verify(mixer.maxScrollY > 0);
            cleanupPerStrip();
        }

        // A double-click by a shaking hand is still exactly 0 dB.
        function test_reset() {
            const fader = control(2, 0, "fader");
            drag(fader, 50);
            verify(strip(2, 0).strip.level < 1);
            mouseDoubleClickSequence(fader, 10, 50);
            compare(strip(2, 0).strip.level, 1);
            tryVerify(() => Rig.value("/output/1/level") === 1);
        }

        function test_width() {
            for (const width of [900, 1280, 1571, 1600, 1920, 3440]) {
                mixer.width = width;
                verify(strip(0, 0).width >= 56);
                const row = mixer.rows[0], right = row.labelWidth + mixer.contentWidth;
                if (mixer.maxScrollX > 0)
                    verify(width < 1590);
                else
                    verify(width - right < 24, "empty: " + (width - right));
            }
        }
    }
}
