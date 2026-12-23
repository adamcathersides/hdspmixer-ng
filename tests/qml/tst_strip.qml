// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    width: 1700
    height: 1000

    MixerView {
        id: mixer
        width: 1700
        height: 1000
    }

    TestCase {
        name: "MixerView"
        when: windowShown

        function init() {
            failOnWarning(/.?/);
            mixer.width = 1700;
            mixer.height = 1000;
            mixer.scrollX = mixer.scrollY = 0;
            Rig.start();
            tryCompare(Mixer, "connected", true);
            tryVerify(() => strip(2, 25) !== null);
            Mixer.selectedPair = 0;
            for (const row of mixer.rows)
                row.expanded = true;
            wait(250); // for rows to unfold
        }
        function cleanup() {
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }

        function pair(row, index) { return mixer.rows[row].list.itemAtIndex(index); }
        function strip(row, channel) {
            const p = pair(row, channel >> 1);
            return p ? p.stripOf(channel & 1) : null;
        }
        function control(row, channel, name) { return findChild(strip(row, channel), name); }
        function drag(item, dy) {
            mousePress(item, item.width / 2, item.height / 2);
            mouseMove(item, item.width / 2, item.height / 2 + dy);
            mouseRelease(item, item.width / 2, item.height / 2 + dy);
        }
        function near(actual, expected, margin = 1e-6) {
            verify(Math.abs(actual - expected) < margin, actual + " is not " + expected);
        }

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
            mouseWheel(control(2, 2, "level"), 5, 5, 0, -120); // nothing there uses the wheel
            verify(mixer.scrollX > 0);
            for (const row of mixer.rows)
                compare(row.list.contentX - row.list.originX, mixer.scrollX);
            // A fader that gets under the pointer while scrolling stays.
            const fader = control(1, 4, "fader"), position = fader.position, x = mixer.scrollX;
            mouseWheel(fader, 10, 50, 0, -120);
            compare(fader.position, position);
            verify(mixer.scrollX > x);
            wait(400);
            mouseWheel(fader, 10, 50, 0, 120);
            verify(fader.position > position);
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

        function focused(row, channel, name) {
            const item = control(row, channel, name);
            verify(item.visualFocus, name + " of " + row + ", " + channel);
            return item;
        }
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

        // From one end of the row to the other, in order.
        function test_tabReachesEverything_data() {
            return [{ tag: "fresh" }, { tag: "after another layout", again: true }];
        }
        function test_tabReachesEverything(data) {
            mixer.width = 900;
            if (data.again) {
                mixer.scrollX = 300;
                Rig.setDoubleSpeed(true);
                tryCompare(Mixer.inputs, "count", 14);
                wait(50);
                Rig.setDoubleSpeed(false);
                tryCompare(Mixer.inputs, "count", 26);
                mixer.scrollX = 0;
                wait(100);
            }
            let last = 0;
            control(0, 0, "name").forceActiveFocus(Qt.TabFocusReason);
            const seen = new Set();
            for (let i = 0; i < 26 * 6 + 13; ++i) {
                const item = mixer.focusItem;
                const strip = mixer.stripAround(item);
                compare(strip ? strip.row : 0, 0);
                if (strip) {
                    verify(strip.strip.channel >= last);
                    last = strip.strip.channel;
                }
                verify(item.visualFocus);
                verify(item.Accessible.name !== "");
                seen.add(item.Accessible.name);
                keyClick(Qt.Key_Tab);
            }
            compare(seen.size, 26 * 6 + 13);
        }

        // Through all rows and back again. The second is a window of 900 x 560.
        function test_tabGoesBackTheSameWay_data() {
            return [
                { tag: "narrow", height: 1000, pause: 1 },
                { tag: "narrow and short", height: 480, pause: 1 },
                { tag: "narrow and short, quickly", height: 480 },
                { tag: "narrow and short, slowly", height: 480, pause: 30 }
            ];
        }
        function test_tabGoesBackTheSameWay(data) {
            mixer.width = 900;
            mixer.height = data.height;
            wait(50);
            verify(mixer.maxScrollX > 0);
            compare(mixer.maxScrollY > 0, data.height < 1000);
            const name = item => {
                const place = mixer.placeOf(item);
                return item.objectName + (place ? " of " + place.row + ", " + place.channel : "");
            };
            const shown = item => {
                if (item.objectName !== "rowHeader")
                    return inView(item);
                const y = item.mapToItem(mixer, 0, 0).y; // it is beside the strips' view
                return Math.min(y + item.height, mixer.viewHeight) - Math.max(y, 0) >= item.height / 2;
            };
            const start = control(0, 0, "name");
            const walk = modifiers => {
                const way = [];
                start.forceActiveFocus(Qt.TabFocusReason);
                do {
                    if (data.pause) {
                        wait(data.pause);
                        verify(shown(mixer.focusItem), name(mixer.focusItem) + " is out of view after " + way.slice(-2).map(name));
                    }
                    way.push(mixer.focusItem);
                    keyClick(Qt.Key_Tab, modifiers);
                } while (mixer.focusItem !== start && way.length < 1000);
                return way;
            };
            const forth = walk(Qt.NoModifier), back = walk(Qt.ShiftModifier);
            // 7 controls on inputs and playbacks, 4 on outputs, links, headers
            compare(new Set(forth).size, forth.length);
            compare(forth.length, 26 * (6 + 6) + 26 * 4 + 3 * 13 + 3);
            compare(back.map(name).join("; "), [start].concat(forth.slice(1).reverse()).map(name).join("; "));
            verify(back.every((item, i) => item === forth[(forth.length - i) % forth.length]));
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

        // A double-click by a shaking hand is still exactly 0 dB.
        function test_reset() {
            const fader = control(2, 0, "fader");
            drag(fader, 50);
            verify(strip(2, 0).strip.level < 1);
            mouseDoubleClickSequence(fader, 10, 50);
            compare(strip(2, 0).strip.level, 1);
            tryVerify(() => Rig.value("/output/1/level") === 1);
        }

        // --- Nothing that moves, hides or reuses strips may change a level.

        // Every send of every mix and all output levels, as shown.
        function levels() {
            const all = [];
            for (let row = 0; row < 2; ++row)
                for (let ch = 0; ch < mixer.rows[row].model.count; ++ch)
                    for (let out = 0; out < Mixer.outputs.count; ++out)
                        all.push(Mixer.cell(row, ch, out).toFixed(6));
            for (let ch = 1; ch <= Mixer.outputs.count; ++ch)
                all.push(Rig.value("/output/" + ch + "/level").toFixed(6));
            return all.join(" ");
        }
        function type(text) {
            for (const c of text)
                keyClick(c);
        }
        function center(item) { return item.mapToItem(mixer, item.width / 2, item.height / 2); }
        // On the view, not on a control: controls move away under the pointer.
        function pressAt(p) { mousePress(mixer, p.x, p.y); }
        function moveTo(p, dx, dy) { mouseMove(mixer, p.x + dx, p.y + dy); }
        function releaseAt(p, dx, dy) { mouseRelease(mixer, p.x + dx, p.y + dy); }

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

        // Whether at least half of it can be seen.
        function inView(item) {
            const p = item.mapToItem(mixer, 0, 0), right = mixer.labelWidth + mixer.viewWidth;
            const w = Math.min(p.x + item.width, right) - Math.max(p.x, mixer.labelWidth);
            const h = Math.min(p.y + item.height, mixer.viewHeight) - Math.max(p.y, 0);
            return w >= item.width / 2 && h >= item.height / 2;
        }

        // Out of view without any scrolling.
        function test_noKeysForWhatIsPushedAway_data() {
            const unfold = () => { mixer.toggleRow(0); mixer.toggleRow(1); };
            return [
                { tag: "rows unfold", height: 480, folded: true, row: 2, channel: 0, act: unfold },
                { tag: "rows unfold, by keyboard", height: 480, folded: true, row: 2, channel: 0, act: unfold, keyboard: true },
                { tag: "shorter", row: 2, channel: 0, act: () => mixer.height = 400 },
                { tag: "shorter, partly", row: 2, channel: 0, act: () => mixer.height = 514 },
                { tag: "narrower", row: 1, channel: 20, act: () => mixer.width = 700 },
                { tag: "narrower, partly", row: 1, channel: 9, act: () => mixer.width = 590 }
            ];
        }
        function test_noKeysForWhatIsPushedAway(data) {
            for (const pause of [0, 20, 300]) {
                mixer.height = data.height ?? 1000;
                mixer.width = 1700;
                mixer.scrollX = mixer.scrollY = 0;
                mixer.rows[0].expanded = mixer.rows[1].expanded = !data.folded;
                wait(300);
                const fader = control(data.row, data.channel, "fader");
                const path = strip(data.row, data.channel).levelPath;
                Mixer.set(path, 0.5);
                if (data.keyboard)
                    fader.forceActiveFocus(Qt.TabFocusReason);
                else
                    mouseClick(fader);
                wait(50);
                verify(inView(fader) && fader.activeFocus);
                data.act();
                for (let i = 0; i < 12; ++i) {
                    wait(pause);
                    const visible = inView(fader), before = fader.position;
                    keyClick(Qt.Key_PageDown);
                    if (!visible)
                        compare(fader.position, before);
                }
                wait(300);
                verify(!inView(fader));
                const before = levels();
                keyClick(Qt.Key_PageDown);
                keyClick(Qt.Key_Home);
                compare(levels(), before);
            }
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
            compare(mixer.stripAround(mixer.focusItem), strip(1, 22));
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

        // The first click closes the menu, the second then meets a strip.
        function test_doubleClickInTheMenu() {
            const solos = () => [0, 1, 2, 3, 4, 5].map(ch => [strip(1, ch).strip.muted, strip(1, ch).strip.soloed].join()).join();
            const before = solos();
            for (const name of ["mute", "solo"]) {
                Mixer.set("/playback/4/send/1/level", 0.5);
                const at = center(control(1, 3, name));
                mouseClick(mixer, at.x - 10, at.y - 21, Qt.RightButton);
                wait(50);
                mouseDoubleClickSequence(mixer, at.x, at.y); // on "Reset"
                compare(Mixer.cell(1, 3, 1), 1);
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
