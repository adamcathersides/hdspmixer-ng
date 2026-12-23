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
                    compare(row.list.contentX, 20);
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
                compare(row.list.contentX, mixer.scrollX);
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

        // From one end of the row to the other.
        function test_tabReachesEverything() {
            mixer.width = 900;
            control(0, 0, "name").forceActiveFocus(Qt.TabFocusReason);
            const seen = new Set();
            for (let i = 0; i < 26 * 6 + 13; ++i) {
                const item = mixer.focusItem;
                const strip = mixer.stripAround(item);
                compare(strip ? strip.row : 0, 0);
                verify(item.visualFocus);
                verify(item.Accessible.name !== "");
                seen.add(item.Accessible.name);
                keyClick(Qt.Key_Tab);
            }
            compare(seen.size, 26 * 6 + 13);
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

        function test_otherLayout() {
            const fader = control(1, 0, "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            Rig.setDoubleSpeed(true);
            tryCompare(Mixer.inputs, "count", 14);
            tryVerify(() => pair(0, 6) && !pair(0, 7));
            verify(pair(0, 0).width > 200);
            mouseRelease(mixer, 10, 70);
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
