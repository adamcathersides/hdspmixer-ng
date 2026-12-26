// SPDX-License-Identifier: GPL-2.0-or-later
// The settings page, and what it does to the meters in the window.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    Component {
        id: mainComponent
        Main { canDraw: true }
    }

    TestCase {
        name: "Settings"
        when: windowShown

        property Main main: null

        function init() {
            failOnWarning(/.?/);
            Look.resetMeters();
            Look.theme = "dark";
            Rig.start();
            main = createTemporaryObject(mainComponent, null);
            main.width = 1500;
            main.height = 900;
            main.requestActivate();
            tryCompare(main, "active", true);
            tryCompare(main, "ready", true);
            mixer().forceActiveFocus();
        }
        function cleanup() {
            Look.theme = "dark";
            Look.faderDoubleClick = true;
            Look.perStripOutputs = false;
            Look.viewButtons = false;
            Look.resetMeters();
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }
        function child(name) { return findChild(main.contentItem, name); }
        function mixer() { return child("mixer"); }
        function page() { return child("settingsPage"); }
        function strip(row, channel) { return mixer().stripOf(row, channel); }
        function open() {
            keyClick(",", Qt.ControlModifier);
            tryCompare(page(), "opacity", 1);
            waitForRendering(main.contentItem);
        }
        function reveal(name) {
            const item = child(name);
            verify(item, name);
            item.forceActiveFocus(Qt.TabFocusReason);
            waitForRendering(main.contentItem);
            return item;
        }

        function test_openAndClose() {
            verify(!page().visible);
            const fader = findChild(strip(1, 2), "fader");
            fader.forceActiveFocus(Qt.TabFocusReason);
            open();
            verify(page().activeFocus);
            keyClick(Qt.Key_Escape);
            tryCompare(page(), "visible", false);
            verify(fader.activeFocus);

            open();
            keyClick(",", Qt.ControlModifier);
            tryCompare(page(), "visible", false);

            const button = child("settings");
            verify(button.Accessible.name !== "");
            mouseClick(button);
            tryCompare(page(), "opacity", 1);
            verify(button.on);
            mouseClick(button);
            tryCompare(page(), "visible", false);
            button.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            tryCompare(page(), "opacity", 1);
            mouseClick(child("closeSettings"));
            tryCompare(page(), "visible", false);
            verify(button.activeFocus);
        }

        // Escape is for what has the focus first, then for the page.
        function test_escapeElsewhere() {
            open();
            const name = findChild(strip(0, 0), "name");
            strip(0, 0).editName();
            verify(name.editing);
            keyClick(Qt.Key_Escape);
            verify(!name.editing);
            verify(page().open);
            keyClick(Qt.Key_Escape);
            verify(!page().open);
        }

        // It is over the right side and hides no more than that.
        function test_place() {
            open();
            const at = page().mapToItem(main.contentItem, 0, 0);
            compare(at.x + page().width, main.width - child("panel").width);
            verify(page().width <= 340);
            const button = child("settings"), b = button.mapToItem(main.contentItem, 0, 0);
            verify(b.y + button.height <= at.y);
            // What is below it gets no clicks and no wheel.
            const before = Rig.cardWrites();
            for (let y = 20; y < page().height; y += 90) {
                mouseWheel(page(), 5, y, 0, 120);
                mouseDoubleClickSequence(page(), 5, y);
            }
            wait(50);
            compare(Rig.cardWrites(), before);
            // The rest works on.
            mousePress(findChild(strip(0, 0), "mute"));
            verify(strip(0, 0).strip.muted);
            mouseRelease(findChild(strip(0, 0), "mute"));
            verify(page().open);
        }

        function test_theServiceDies() {
            open();
            Rig.stop();
            tryCompare(main, "ready", false);
            Rig.start();
            tryCompare(main, "ready", true);
            verify(!page().open);
            tryVerify(() => mixer().activeFocus);
            open();
            keyClick(Qt.Key_Escape);
            verify(!page().open);
        }

        // --- No key may act on what is under the page

        function pageLeft() { return page().mapToItem(main.contentItem, 0, 0).x; }
        function inSight(item) {
            const x = item.mapToItem(main.contentItem, 0, 0).x;
            return x >= 0 && x + item.width / 2 <= pageLeft();
        }
        function focusInSight() {
            const item = main.activeFocusItem;
            return mixer().placeOf(item) !== null && inSight(item);
        }

        function test_arrowsPastTheVisibleStrips() {
            open();
            const width = strip(1, 0).width, scrolled = mixer().maxScrollX;
            findChild(strip(1, 0), "fader").forceActiveFocus(Qt.TabFocusReason);
            for (let channel = 1; channel < 26; ++channel) {
                keyClick(Qt.Key_Right);
                compare(main.activeFocusItem, findChild(strip(1, channel), "fader"));
                verify(focusInSight(), "channel " + channel);
            }
            compare(strip(1, 0).width, width);
            Mixer.set("/playback/26/send/1/level", 0.5);
            keyClick(Qt.Key_Up);
            verify(strip(1, 25).strip.level > 0.5);
            // Without the page, nothing is scrolled further than there is.
            keyClick(Qt.Key_Escape);
            verify(!page().open);
            verify(mixer().maxScrollX < scrolled);
            compare(mixer().scrollX, mixer().maxScrollX);
        }

        function test_tabPastTheVisibleStrips() {
            open();
            findChild(strip(0, 16), "fader").forceActiveFocus(Qt.TabFocusReason);
            let passed = 0;
            for (let i = 0; i < 80 && mixer().placeOf(main.activeFocusItem)?.row === 0; ++i) {
                tryVerify(focusInSight);
                passed = Math.max(passed, mixer().placeOf(main.activeFocusItem).channel);
                keyClick(Qt.Key_Tab);
            }
            compare(passed, 25);
        }

        function test_backTabOutOfThePage() {
            open();
            child("closeSettings").forceActiveFocus(Qt.TabFocusReason); // the first
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            verify(mixer().placeOf(main.activeFocusItem) !== null);
            tryVerify(focusInSight);
        }

        function test_focusedStripGetsCovered() {
            const fader = findChild(strip(1, 23), "fader");
            mixer().focusControl(1, 23, strip(1, 23).controls.indexOf(fader));
            verify(fader.activeFocus);
            const place = strip => { const p = strip.mapToItem(main.contentItem, 0, 0); return [p.x, p.y, strip.width, strip.height]; };
            const before = place(strip(1, 23));
            open();
            verify(!inSight(fader));
            compare(place(strip(1, 23)), before);
            // The focus comes back to it with nobody seeing it: keys have no effect.
            mixer().forceActiveFocus(Qt.OtherFocusReason);
            Mixer.set("/playback/24/send/1/level", 0.5);
            for (const key of [Qt.Key_Up, Qt.Key_PageUp, Qt.Key_Space]) {
                const seen = inSight(main.activeFocusItem);
                keyClick(key);
                verify(seen || Math.abs(strip(1, 23).strip.level - 0.5) < 1e-9);
            }
            keyClick(Qt.Key_Escape);

            mixer().scrollX = 0; // the keys may have scrolled
            mixer().focusControl(1, 23, strip(1, 23).controls.indexOf(fader));
            open();
            keyClick(Qt.Key_Escape);
            verify(fader.activeFocus);
            compare(place(strip(1, 23)), before);
        }

        function test_matrixUnderThePage() {
            keyClick("x");
            const cells = child("matrix").cells, matrix = cells.matrix;
            const cellInSight = column => {
                const x = matrix.mapToItem(main.contentItem, matrix.columnX(column), 0).x;
                return x >= 0 && x + matrix.cellSize.width / 2 <= pageLeft();
            };
            open();
            cells.forceActiveFocus(Qt.TabFocusReason);
            const size = matrix.cellSize;
            for (let column = 1; column < 26; ++column) {
                keyClick(Qt.Key_Right);
                compare(cells.focusColumn, column);
                verify(cellInSight(column), "column " + column);
            }
            compare(matrix.cellSize, size);
            keyClick(Qt.Key_Escape);
            compare(child("matrix").scrollX, child("matrix").maxScrollX);

            // Covered by the page: the first key only shows the cell.
            open();
            verify(!cellInSight(25));
            cells.forceActiveFocus(Qt.OtherFocusReason);
            const before = Mixer.cell(0, 0, 25);
            keyClick(Qt.Key_Return);
            compare(Mixer.cell(0, 0, 25), before);
            verify(cellInSight(25));
            keyClick(Qt.Key_Return);
            verify(Mixer.cell(0, 0, 25) !== before);

            // Shift+Tab out of the page
            keyClick(Qt.Key_Escape);
            open();
            verify(!cellInSight(25));
            child("closeSettings").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            verify(cells.activeFocus);
            tryVerify(() => cellInSight(25));
        }

        // Something else may stand between the views and the window's edge.
        function test_coveredWidthIsTheOverlap() {
            compare(mixer().covered, 0);
            open();
            const beside = child("panel").width;
            for (const view of [mixer(), child("matrix")]) {
                compare(view.covered, page().width);
                view.anchors.rightMargin = beside + 220;
                compare(view.covered, page().width - 220);
                view.anchors.rightMargin = beside + 400;
                compare(view.covered, 0);
                view.anchors.rightMargin = beside;
            }
            mixer().anchors.rightMargin = beside + 220;
            findChild(strip(2, 0), "fader").forceActiveFocus(Qt.TabFocusReason);
            for (let channel = 1; channel < 26; ++channel) {
                keyClick(Qt.Key_Right);
                verify(focusInSight(), "channel " + channel);
            }
            keyClick(Qt.Key_Escape);
            compare(mixer().covered, 0);
        }

        function test_choices_data() {
            return [
                { tag: "shows", setting: "meterShows", values: ["both", "peak", "rms"] },
                { tag: "range", setting: "meterRange", values: [40, 60, 90] },
                { tag: "fall", setting: "meterFall", values: ["slow", "medium", "fast"] },
                { tag: "hold", setting: "meterHold", values: [0, 1.5, 5, -1] },
                { tag: "over", setting: "overHold", values: ["3", "click"] }
            ];
        }
        function test_choices(data) {
            open();
            const buttons = data.values.map(value => child(data.setting + "=" + value));
            for (let i = 0; i < buttons.length; ++i) {
                reveal(data.setting + "=" + data.values[i]);
                verify(buttons[i].Accessible.name.length > buttons[i].text.length);
                verify(buttons[i].width >= buttons[i].contentItem.implicitWidth, buttons[i].text);
                mouseClick(buttons[i]);
                compare(Look[data.setting], data.values[i]);
                for (const button of buttons)
                    compare(button.on, button === buttons[i]);
            }
            // By keyboard: left and right choose, and the focus goes along.
            for (let i = buttons.length - 2; i >= 0; --i) {
                keyClick(Qt.Key_Left);
                compare(Look[data.setting], data.values[i]);
                verify(buttons[i].visualFocus);
            }
            keyClick(Qt.Key_Left);
            compare(Look[data.setting], data.values[0]);
            keyClick(Qt.Key_Right);
            compare(Look[data.setting], data.values[1]);
        }

        function test_themes() {
            const names = ["dark", "light", "contrast", "classic", "solarizedDark", "solarizedLight"];
            open();
            const previews = names.map(name => reveal("theme=" + name));
            const titles = previews.map(preview => preview.Accessible.name);
            compare(new Set(titles).size, 6);
            for (let i = 0; i < 6; ++i) {
                compare(previews[i].Accessible.role, Accessible.RadioButton);
                reveal("theme=" + names[i]);
                mouseClick(previews[i]);
                compare(Look.theme, names[i]);
                verify(Qt.colorEqual(main.color, previews[i].theme.ground));
                for (const preview of previews) {
                    compare(preview.Accessible.checked, preview === previews[i]);
                    // Not by colour alone
                    compare(findChild(preview, "check").visible, preview === previews[i]);
                }
            }
            // The arrow keys go through them, in rows of three; Tab stops once.
            keyClick(Qt.Key_Left);
            compare(Look.theme, "solarizedDark");
            verify(previews[4].visualFocus);
            keyClick(Qt.Key_Up);
            compare(Look.theme, "light");
            keyClick(Qt.Key_Up);
            compare(Look.theme, "light");
            keyClick(Qt.Key_Right);
            compare(Look.theme, "contrast");
            keyClick(Qt.Key_Down);
            compare(Look.theme, "solarizedLight");
            keyClick(Qt.Key_Right);
            compare(Look.theme, "solarizedLight");
            verify(previews[5].visualFocus);
            keyClick(Qt.Key_Tab);
            verify(!previews.some(preview => preview.activeFocus));
            keyClick(Qt.Key_Backtab);
            verify(previews[5].visualFocus);
        }

        function test_switches() {
            open();
            for (const name of ["meterRmsPlus3", "meterSegments"]) {
                const button = reveal(name);
                verify(button.Accessible.name !== "");
                mouseClick(button);
                compare(Look[name], true);
                verify(button.on);
                keyClick(Qt.Key_Space);
                compare(Look[name], false);
            }
        }

        function test_perStripOutputs() {
            const title = child("title");
            verify(title.text.startsWith("Mix to"));
            keyClick(Qt.Key_S);
            verify(Look.perStripOutputs && Mixer.perStrip);
            compare(title.text, "Per-strip outputs");
            keyClick(Qt.Key_S);
            verify(!Look.perStripOutputs && !Mixer.perStrip);
            keyClick(Qt.Key_X); // does nothing in the matrix
            keyClick(Qt.Key_S);
            verify(!Mixer.perStrip);
            keyClick(Qt.Key_X);
            open();
            const button = reveal("perStripOutputs");
            mouseClick(button);
            verify(button.on && Mixer.perStrip);
        }
        function test_viewButtons() {
            child("panel").expanded = true; // the tests' screen is small
            const view = child("view");
            verify(!view.visible);
            open();
            const button = reveal("viewButtons");
            verify(!button.on);
            mouseClick(button);
            verify(button.on && view.visible);
        }
        function test_faderDoubleClick() {
            open();
            const button = reveal("faderDoubleClick"), fader = findChild(strip(0, 0), "fader");
            verify(button.on && child("hint").text.includes("0 dB"));
            mouseClick(button);
            compare(Look.faderDoubleClick, false);
            verify(!button.on && !child("hint").text.includes("0 dB"));
            const before = fader.position;
            mouseDoubleClickSequence(fader);
            compare(fader.position, before);
            wait(Application.styleHints.mouseDoubleClickInterval + 50);
            Look.resetMeters(); // is none of theirs
            compare(Look.faderDoubleClick, false);
            mouseClick(button);
            mouseDoubleClickSequence(fader);
            tryVerify(() => Math.abs(fader.position - fader.defaultPosition) < 1e-3);
        }

        function withoutTip(item) {
            if (!item.visible)
                return [];
            const own = item instanceof ToggleButton && item.tip === "" ? [item.objectName || item.text] : [];
            return Array.from(item.children).reduce((all, c) => all.concat(withoutTip(c)), own);
        }
        function test_everySettingHasATip() {
            open();
            compare(withoutTip(page()).join(), "closeSettings");
            verify(child("overSamples").tip !== "");
        }

        function test_overSamples() {
            open();
            const box = reveal("overSamples");
            verify(box.Accessible.name !== "");
            keyClick(Qt.Key_Up);
            compare(Look.overSamples, 2);
            compare(Mixer.meters.overSamples, 2);
            mouseClick(box.up.indicator);
            compare(Look.overSamples, 3);
            mouseClick(box.down.indicator);
            compare(Look.overSamples, 2);
            for (let i = 0; i < 20; ++i)
                keyClick(Qt.Key_Up);
            compare(Look.overSamples, 15);
            Look.resetMeters();
            compare(box.value, 1);
        }

        // Settings without an effect say so.
        function test_withoutEffect() {
            open();
            verify(child("meterHold=0").enabled && child("meterRmsPlus3").enabled);
            Look.meterShows = "peak"; // which has a line, too
            verify(child("meterHold=0").enabled && !child("meterRmsPlus3").enabled);
            Look.meterShows = "rms";
            verify(!child("meterHold=0").enabled && child("meterRmsPlus3").enabled);
        }

        function test_backToDefaults() {
            open();
            const button = child("defaults");
            verify(!button.enabled);
            Look.meterRange = 90;
            Look.meterSegments = true;
            Look.overSamples = 7;
            verify(button.enabled);
            reveal("defaults");
            mouseClick(button);
            compare([Look.meterRange, Look.meterSegments, Look.overSamples], [60, false, 1]);
            verify(page().activeFocus); // the button has nothing more to do
            keyClick(Qt.Key_Escape);
            verify(!page().open);
        }

        // In a small window it scrolls, also by keyboard.
        function test_smallWindow() {
            main.width = 640;
            main.height = 400;
            open();
            for (const name of ["defaults", "meterShows=both", "overSamples"]) {
                Look.meterRange = 90; // so that there is something to reset
                const item = reveal(name), y = item.mapToItem(page(), 0, 0).y;
                verify(y >= 0 && y + item.height <= page().height, name + " at " + y);
            }
            // The button is still in the window.
            const button = child("settings");
            verify(button.mapToItem(main.contentItem, 0, 0).x + button.width <= main.width);
        }

        function test_metersChangeAtOnce() {
            const meter = findChild(strip(0, 0), "meter");
            compare(meter.look, Look);
            compare(findChild(strip(0, 0), "partnerMeter").look, Look);
            compare(Mixer.meters.overHoldMs, 0);
            Look.overHold = "3";
            compare(Mixer.meters.overHoldMs, 3000);
            compare(Mixer.meters.holdPeaks, false);
            Look.meterHold = -1;
            compare(Mixer.meters.holdPeaks, true);
        }

        SignalSpy {
            id: cleared
            target: Mixer.meters
            signalName: "heldCleared"
        }
        function test_clickClearsAll() {
            for (let ch = 1; ch <= 3; ++ch)
                Mixer.set("/playback/" + ch + "/send/1/level", 2);
            tryCompare(Mixer.meters, "anyOver", true, 10000);
            Mixer.set("/playback/1/send/1/level", 0);
            Mixer.set("/playback/2/send/1/level", 0);
            Mixer.set("/playback/3/send/1/level", 0);
            wait(100);
            cleared.clear();
            const meter = findChild(strip(0, 0), "meter");
            mouseMove(meter, 3, 40);
            tryCompare(Tips, "visible", true, 2000);
            verify(Tips.text.includes("peaks") && Tips.text.includes("over"));
            mouseClick(meter, 3, 1); // the over light
            compare(cleared.count, 1);
            compare(Mixer.meters.anyOver, false);
            mouseClick(meter, 3, 40);
            compare(cleared.count, 2);
            // And without a mouse.
            open();
            reveal("clearHeld");
            keyClick(Qt.Key_Return);
            compare(cleared.count, 3);
        }
    }
}
