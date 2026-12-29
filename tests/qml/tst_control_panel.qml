// SPDX-License-Identifier: GPL-2.0-or-later
// The panel at the right, and what the roles look like in the strips and their menu.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    Component {
        id: mainComponent
        Main {
            canDraw: true
            panelFoldsBelow: 100 // the tests' screen is small
        }
    }
    Component {
        id: narrowComponent
        Main { canDraw: true }
    }
    Component {
        id: otherWindow
        Window {
            width: 100
            height: 100
            visible: true
        }
    }

    TestCase {
        name: "ControlPanel"
        when: windowShown

        property Main main: null

        function init() {
            failOnWarning(/.?/);
            main = createTemporaryObject(mainComponent, null);
            main.width = 1300;
            main.height = 800;
            main.requestActivate();
            tryCompare(main, "active", true);
            start();
        }
        function cleanup() {
            Rig.stop();
            Look.theme = "dark";
            Look.viewButtons = false;
            Look.perStripOutputs = false;
            Look.inputsPostFader = false;
            Look.playbacksPostFader = false;
            tryCompare(Mixer, "connected", false);
            Mixer.selectedPair = 0;
        }
        function start() {
            Rig.start();
            tryCompare(main, "ready", true);
            mixer().forceActiveFocus();
        }
        // Main, Speaker B, one pair of phones, and a microphone
        function assign() {
            Mixer.setRole(0, "main");
            Mixer.setRole(1, "speakerB");
            Mixer.setRole(2, "phones1");
            Mixer.setTalkInput(1);
            tryCompare(Mixer, "talkInput", 1);
            waitForRendering(main.contentItem);
        }
        function mixer() { return child("mixer"); }
        function child(name) { return findChild(main.contentItem, name); }
        function pair(row, index) { return mixer().rows[row].list.itemAtIndex(index); }
        function strip(row, channel) { return pair(row, channel >> 1).stripOf(channel & 1); }
        function onAtService(path) { return Rig.value(path) === 1; }
        function near(actual, expected) {
            verify(Math.abs(actual - expected) < 1e-3, actual + " is not " + expected);
        }

        // --- The view

        function test_viewRows() {
            Look.viewButtons = true;
            main.height = 1000;
            waitForRendering(main.contentItem);
            ["viewInputs", "viewPlaybacks", "viewOutputs"].forEach((name, row) => {
                const button = child(name);
                verify(button.on && mixer().rows[row].expanded, name);
                mouseClick(button);
                verify(!button.on && !mixer().rows[row].expanded, name);
                keyClick(Qt.Key_1 + row); // both show the same
                verify(button.on && mixer().rows[row].expanded, name);
            });
        }
        function test_viewSubmix() {
            Look.viewButtons = true;
            main.height = 1000;
            waitForRendering(main.contentItem);
            const button = child("viewSubmix");
            verify(button.on && !Mixer.perStrip);
            mouseClick(button);
            verify(!button.on && Mixer.perStrip);
            keyClick(Qt.Key_S);
            verify(button.on && !Mixer.perStrip);
            keyClick(Qt.Key_X); // there is nothing of it in the matrix
            verify(child("view").visible && !button.enabled);
            mouseClick(button);
            verify(button.on && !Mixer.perStrip);
            keyClick(Qt.Key_X);
            verify(button.enabled);
        }

        // --- The meters

        function test_metersPostFader_data() {
            return [{ tag: "inputs", setting: "inputsPostFader", other: "playbacksPostFader" },
                    { tag: "playbacks", setting: "playbacksPostFader", other: "inputsPostFader" }];
        }
        function test_metersPostFader(data) {
            main.height = 1000;
            waitForRendering(main.contentItem);
            const button = child(data.setting);
            verify(!button.on && !Mixer[data.setting]);
            mouseClick(button);
            verify(button.on && Look[data.setting] && Mixer[data.setting]);
            verify(!Look[data.other] && !Mixer[data.other]);
            mouseClick(button);
            verify(!button.on && !Mixer[data.setting]);
        }

        // --- What there is

        function test_withoutMain() {
            const line = child("noMain");
            verify(line.visible);
            compare(line.text, "To enable dim, mono and talkback, right-click an output and select Main.");
            for (const name of ["dim", "mono", "speakerB", "talk", "dimLevel", "talkLevel"])
                verify(!child(name).visible, name);
            for (const key of "dobt")
                keyClick(key);
            wait(50);
            for (const path of ["/master/dim", "/master/mono", "/master/speakerB", "/talkback/on"])
                compare(Rig.value(path), 0);
        }

        function test_onlyWhatHasARole() {
            const seen = () => ["noMain", "dim", "mono", "speakerB", "talk", "dimLevel", "talkLevel"].filter(name => child(name).visible).join(" ");
            Mixer.setRole(0, "main");
            tryCompare(Mixer, "mainPair", 0);
            compare(seen(), "dim mono dimLevel");
            Mixer.setRole(1, "speakerB");
            tryCompare(Mixer, "speakerBPair", 1);
            compare(seen(), "dim mono speakerB dimLevel");
            Mixer.setTalkInput(3);
            tryCompare(Mixer, "talkInput", 3);
            compare(seen(), "dim mono speakerB talk dimLevel talkLevel");
        }

        function test_switches_data() {
            return [
                { tag: "dim", key: "d", path: "/master/dim" },
                { tag: "mono", key: "o", path: "/master/mono" },
                { tag: "speakerB", key: "b", path: "/master/speakerB" }
            ];
        }
        function test_switches(data) {
            assign();
            const button = child(data.tag);
            mousePress(button); // acts at once
            verify(button.on);
            mouseRelease(button);
            tryVerify(() => onAtService(data.path));
            keyClick(data.key);
            verify(!button.on);
            tryVerify(() => !onAtService(data.path));
            keyPress(data.key);
            Rig.repeatKey(data.key.toUpperCase().charCodeAt(0), data.key);
            keyRelease(data.key);
            verify(button.on);
            button.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            verify(!button.on);
            // Also in the matrix, and with the panel folded
            keyClick("x");
            keyClick("c");
            keyClick(data.key);
            tryVerify(() => onAtService(data.path));
        }

        function test_lettersInAFieldAreText() {
            assign();
            strip(0, 4).editName();
            for (const c of "dobtc")
                keyClick(c);
            keyClick(Qt.Key_Return);
            compare(strip(0, 4).strip.name, "dobtc");
            verify(!Mixer.dim && !Mixer.mono && !Mixer.speakerB && !Mixer.talkback);
            verify(child("panel").expanded);
        }

        function test_levels() {
            assign();
            compare(child("dimLevel").text, "-20.0");
            compare(child("talkLevel").text, "0.0");
            for (const [name, path] of [["dimLevel", "/master/dimLevel"], ["talkLevel", "/talkback/level"]]) {
                mouseClick(child(name));
                for (const c of "-12")
                    keyClick(c);
                keyClick(Qt.Key_Return);
                compare(child(name).text, "-12.0");
                tryVerify(() => Math.abs(Rig.value(path) - 0.2512) < 1e-3);
                mouseClick(child(name));
                for (const c of "+6")
                    keyClick(c);
                mouseClick(child("panel"), 100, child("panel").height - 5); // beside everything
                compare(child(name).text, "0.0"); // the most there is
            }
        }

        // --- Talk. A microphone is open meanwhile.

        // The ways to hold it, to go on holding, and to let go
        function holds() {
            const talk = child("talk");
            const at = Qt.point(talk.width / 2, talk.height / 2);
            const touch = () => touchEvent(talk);
            return {
                "pointer": {
                    press: () => mousePress(talk),
                    goOn: () => { mouseMove(talk, at.x + 3, at.y); mouseMove(talk, at.x, at.y); },
                    release: () => mouseRelease(talk)
                },
                "touch": {
                    press: () => touch().press(1, talk).commit(),
                    goOn: () => { touch().move(1, talk, at.x + 3, at.y).commit(); touch().move(1, talk, at.x, at.y).commit(); },
                    release: () => touch().release(1, talk).commit()
                },
                "Space": {
                    press: () => { talk.forceActiveFocus(Qt.TabFocusReason); keyPress(Qt.Key_Space); },
                    goOn: () => Rig.repeatKey(Qt.Key_Space, " "),
                    release: () => keyRelease(Qt.Key_Space)
                },
                "T": {
                    press: () => keyPress(Qt.Key_T),
                    goOn: () => Rig.repeatKey(Qt.Key_T, "t"),
                    release: () => keyRelease(Qt.Key_T)
                }
            };
        }
        readonly property list<string> ways: ["pointer", "touch", "Space", "T"]
        function verifyTalks() {
            verify(Mixer.talkback && child("talk").on);
            tryVerify(() => onAtService("/talkback/on"));
        }
        function verifySilent() {
            verify(!Mixer.talkback && !child("talk").on);
            tryVerify(() => !onAtService("/talkback/on"));
        }

        function test_talkWhileHeld_data() { return ways.map(way => ({ tag: way })); }
        function test_talkWhileHeld(data) {
            assign();
            const hold = holds()[data.tag];
            for (let i = 0; i < 2; ++i) {
                hold.press();
                verifyTalks();
                for (let k = 0; k < 3; ++k)
                    hold.goOn();
                wait(50);
                verifyTalks();
                hold.release();
                verifySilent();
                wait(50);
                verifySilent();
            }
        }

        // A finger that slips off goes on talking, and ends it wherever it lets go.
        function test_releaseOutside_data() { return [{ tag: "pointer" }, { tag: "touch" }]; }
        function test_releaseOutside(data) {
            assign();
            const talk = child("talk");
            for (const [x, y] of [[-60, 10], [50, 300], [-900, -100]]) {
                if (data.tag === "pointer") {
                    mousePress(talk);
                    mouseMove(talk, x, y);
                    verifyTalks();
                    mouseRelease(talk, x, y);
                } else {
                    touchEvent(talk).press(1, talk).commit();
                    touchEvent(talk).move(1, talk, x, y).commit();
                    verifyTalks();
                    touchEvent(talk).release(1, talk, x, y).commit();
                }
                verifySilent();
            }
        }

        function test_touchCancel() {
            assign();
            touchEvent(child("talk")).press(1, child("talk")).commit();
            verifyTalks();
            Rig.cancelTouch();
            verifySilent();
            touchEvent(child("talk")).press(1, child("talk")).commit();
            verifyTalks();
            touchEvent(child("talk")).release(1, child("talk")).commit();
            verifySilent();
        }

        function test_otherButtonsDoNotTalk() {
            assign();
            mouseClick(child("talk"), 20, 20, Qt.RightButton);
            for (const key of [Qt.Key_Return, Qt.Key_Enter]) {
                child("talk").forceActiveFocus(Qt.TabFocusReason);
                keyPress(key);
                verify(!Mixer.talkback);
                keyRelease(key);
            }
        }

        // The release goes to whatever has the focus then.
        function test_focusMovesWhileHeld() {
            assign();
            keyPress(Qt.Key_T);
            verifyTalks();
            mouseClick(child("dimLevel"));
            verify(child("dimLevel").editing);
            keyRelease(Qt.Key_T);
            verifySilent();
            keyClick(Qt.Key_Escape);

            keyPress(Qt.Key_T);
            mouseClick(child("showMatrix"));
            verifyTalks();
            keyRelease(Qt.Key_T);
            verifySilent();

            // Space would go to another control from now on.
            child("talk").forceActiveFocus(Qt.TabFocusReason);
            keyPress(Qt.Key_Space);
            verifyTalks();
            keyClick(Qt.Key_Tab);
            verifySilent();
            keyRelease(Qt.Key_Space);
        }

        // The key goes on repeating, and must not type into a field.
        function test_heldKeyDoesNotType() {
            assign();
            keyPress(Qt.Key_T);
            mouseClick(child("dimLevel"));
            const field = main.activeFocusItem, before = field.text;
            verify(field instanceof TextInput);
            for (let i = 0; i < 3; ++i)
                Rig.repeatKey(Qt.Key_T, "t");
            compare(field.text, before);
            verifyTalks();
            keyRelease(Qt.Key_T);
            verifySilent();
            keyClick("t");
            compare(field.text, "t");
            keyClick(Qt.Key_Escape);
        }

        function test_otherKeysWhileHeld() {
            assign();
            keyPress(Qt.Key_T);
            keyClick("d");
            verify(Mixer.dim);
            verifyTalks();
            keyRelease(Qt.Key_T);
            verifySilent();
        }

        function endings() {
            return {
                "window deactivated": () => {
                    const other = createTemporaryObject(otherWindow, null);
                    other.requestActivate();
                    tryCompare(main, "active", false);
                },
                "window hidden": () => main.hide(),
                "window minimized": () => main.showMinimized(),
                "window closed": () => main.close(),
                "no talk input": () => { Mixer.setTalkInput(-1); tryCompare(Mixer, "talkInput", -1); },
                "no Main": () => { Mixer.setRole(0, "none"); tryCompare(Mixer, "mainPair", -1); },
                "hidden": () => child("talk").parent.visible = false,
                "disabled": () => child("talk").enabled = false,
                "panel disabled": () => child("panel").enabled = false,
                "card lost": () => { Rig.setPresent(false); tryCompare(main, "ready", false); },
                "folded": () => child("panel").toggle(),
                "menu": () => { mixer().stripMenu.openFor(strip(0, 2), 10, 10); tryCompare(mixer().stripMenu, "visible", true); },
                "off by itself": () => { Rig.set("/talkback/on", 0); tryCompare(Mixer, "talkback", false); }
            };
        }
        function test_endings_data() {
            const rows = [];
            for (const ending of Object.keys(endings()))
                for (const way of ways)
                    rows.push({ tag: ending + ", " + way, ending: ending, way: way });
            return rows;
        }
        function test_endings(data) {
            assign();
            const hold = holds()[data.way];
            hold.press();
            verifyTalks();
            endings()[data.ending]();
            tryVerify(() => !Mixer.talkback);
            verifySilent();
            if (main.active)
                hold.goOn(); // still down
            wait(50);
            verifySilent();
            hold.release();
            wait(20);
            verifySilent();
        }

        // After all that a new press works as ever.
        function test_nextPress_data() { return ways.map(way => ({ tag: way })); }
        function test_nextPress(data) {
            assign();
            const hold = holds()[data.tag];
            const toggle = () => child("panel").toggle();
            const act = endings();
            for (const [end, undo] of [
                [act["off by itself"], () => {}],
                [act["folded"], toggle],
                [act["disabled"], () => child("talk").enabled = true],
                [act["menu"], () => { mixer().stripMenu.close(); tryCompare(mixer().stripMenu, "visible", false); }],
                [act["window deactivated"], () => { main.requestActivate(); tryCompare(main, "active", true); }]
            ]) {
                hold.press();
                verifyTalks();
                end();
                tryVerify(() => !Mixer.talkback);
                hold.release();
                undo();
                waitForRendering(main.contentItem, 100);
                verifySilent();
                hold.press();
                verifyTalks();
                hold.release();
                verifySilent();
            }
        }

        function test_serviceGoneWhileHeld() {
            assign();
            mousePress(child("talk"));
            verifyTalks();
            Rig.stop();
            tryCompare(Mixer, "talkback", false);
            Rig.start();
            tryCompare(main, "ready", true);
            wait(50);
            verifySilent();
            mouseRelease(main.contentItem, 5, 5);
            verifySilent();
        }

        function test_windowDestroyedWhileHeld() {
            assign();
            keyPress(Qt.Key_T);
            verifyTalks();
            main.destroy();
            wait(0);
            tryVerify(() => !onAtService("/talkback/on"));
            main = null;
        }

        function test_noTalkBehindAMenu() {
            assign();
            mixer().stripMenu.openFor(strip(0, 2), 10, 10);
            tryCompare(mixer().stripMenu, "visible", true);
            keyPress(Qt.Key_T);
            verifySilent();
            keyRelease(Qt.Key_T);
            for (const way of ["pointer", "touch"]) { // that closes the menu, and no more
                mixer().stripMenu.openFor(strip(0, 2), 10, 10);
                tryCompare(mixer().stripMenu, "visible", true);
                holds()[way].press();
                wait(20);
                verifySilent();
                holds()[way].release();
                verifySilent();
                tryCompare(mixer().stripMenu, "visible", false);
            }
        }

        // The button is not in view, but the bar and the strips say it.
        function test_keyWhileFolded() {
            assign();
            keyClick("c");
            keyPress(Qt.Key_T);
            tryVerify(() => onAtService("/talkback/on"));
            verify(findChild(child("panel"), "barLights").texts.includes("Talk"));
            verify(findChild(strip(0, 1), "talkBadge").lit);
            keyRelease(Qt.Key_T);
            tryVerify(() => !onAtService("/talkback/on"));
        }

        // --- Folding

        function test_folding() {
            const panel = child("panel"), header = child("panelHeader");
            verify(panel.expanded);
            compare(panel.width, 220);
            compare(mixer().width, 1300 - 220);
            compare(child("matrix").width, 1300 - 220);
            keyClick("c");
            verify(!panel.expanded && !child("noMain").visible);
            verify(panel.width < 40);
            compare(mixer().width, 1300 - panel.width);
            waitForRendering(main.contentItem);
            mouseClick(header);
            verify(panel.expanded);
            tryCompare(findChild(panel, "guard"), "visible", false);
            mouseClick(header);
            verify(!panel.expanded);
            for (const key of [Qt.Key_Return, Qt.Key_Space]) {
                header.forceActiveFocus(Qt.TabFocusReason);
                keyClick(key);
            }
            verify(!panel.expanded && header.activeFocus);
            for (const key of [Qt.Key_Return, Qt.Key_Enter]) {
                const before = panel.expanded;
                keyPress(key);
                for (let i = 0; i < 4; ++i) {
                    Rig.repeatKey(key, "\r");
                    compare(panel.expanded, !before);
                }
                keyRelease(key);
            }
        }

        function test_foldingTakesTheFocusAlong() {
            assign();
            child("mono").forceActiveFocus(Qt.TabFocusReason);
            keyClick("c");
            verify(child("panelHeader").visualFocus);
            keyClick(Qt.Key_Space);
            verify(child("panel").expanded && !Mixer.mono);
            mouseClick(child("dimLevel"));
            keyClick("3");
            child("panel").toggle();
            verify(!child("dimLevel").editing);
            compare(child("dimLevel").text, "-20.0");
        }

        // The second click must not hit what has come under the pointer.
        function test_doubleClickOnTheHeader() {
            const panel = child("panel"), header = child("panelHeader");
            Mixer.set("/input/9/pan", 0.5);
            const before = [0, 1, 2].map(row => mixer().rows[row].expanded).join();
            const at = header.mapToItem(main.contentItem, 10, header.height / 2);
            mouseClick(main.contentItem, at.x, at.y);
            mouseClick(main.contentItem, at.x, at.y);
            verify(!panel.expanded && !mixer().stripAround(main.activeFocusItem));
            compare([0, 1, 2].map(row => mixer().rows[row].expanded).join(), before);
            wait(300);
            assign();
            keyClick("c");
            waitForRendering(main.contentItem); // the buttons get their places
            for (const name of ["talk", "speakerB"]) {
                const button = child(name);
                const y = button.mapToItem(panel, 0, button.height / 2).y;
                keyClick("c");
                wait(250);
                mouseClick(panel, 16, y); // unfolds it
                verify(panel.expanded);
                mousePress(panel, panel.width - 20, y);
                verify(!Mixer.talkback && !Mixer.speakerB);
                mouseRelease(panel, panel.width - 20, y);
                wait(250);
                tryVerify(() => !findChild(panel, "guard").visible); // later on a slow computer
                mousePress(panel, panel.width - 20, y); // it was there
                verify(button.on);
                mouseRelease(panel, panel.width - 20, y);
            }
        }

        function test_theWindowRemembers() {
            const make = component => {
                const window = createTemporaryObject(component, null, { memory: Rig.newMemory() });
                tryCompare(window, "ready", true);
                return window;
            };
            const leave = window => { window.close(); window.destroy(); wait(0); };
            const panel = window => findChild(window.contentItem, "panel");
            let window = make(mainComponent);
            verify(panel(window).expanded);
            panel(window).toggle();
            compare(window.memory.panel, false);
            leave(window);
            window = make(mainComponent);
            verify(!panel(window).expanded);
            panel(window).toggle();
            leave(window);

            // Too narrow for it. But that is not what the user wants for a wide one.
            window = make(narrowComponent);
            verify(window.width < 1100);
            verify(!panel(window).expanded);
            compare(window.memory.panel, true);
            panel(window).toggle();
            verify(panel(window).expanded);
            panel(window).toggle(); // nor is this
            compare(window.memory.panel, true);
            leave(window);
            window = make(mainComponent);
            verify(panel(window).expanded);
            leave(window);
        }

        function test_lowWindow_data() { return [{ tag: "dark" }, { tag: "classic" }]; }
        function test_lowWindow(data) {
            Look.theme = data.tag;
            assign();
            main.height = 400;
            main.width = 640;
            const panel = child("panel"), field = child("talkLevel");
            waitForRendering(main.contentItem);
            const inView = item => {
                const y = item.mapToItem(panel, 0, 0).y;
                return y >= child("panelHeader").height && y + item.height <= panel.height;
            };
            panel.anchors.bottomMargin = 180; // lower than any window, for what is still to come
            waitForRendering(main.contentItem);
            verify(panel.maxScroll > 0);
            verify(!inView(field));
            mouseWheel(panel, 60, 60, 0, -1200);
            compare(panel.scrollY, panel.maxScroll);
            verify(inView(child("playbacksPostFader")));
            panel.scrollY = 0;
            field.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => inView(field));
        }

        // --- Strips

        function test_badges() {
            const text = (row, index) => findChild(pair(row, index), "roleBadge")?.text ?? "";
            compare([0, 1, 2, 3].map(i => text(2, i)).join(), ",,,");
            assign();
            Mixer.setRole(3, "phones4");
            tryVerify(() => text(2, 3) === "Ph 4");
            compare([0, 1, 2, 4].map(i => text(2, i)).join(), "Main,B,Ph 1,");
            compare(findChild(strip(0, 1), "talkBadge").text, "Talk");
            verify(!findChild(strip(0, 0), "talkBadge"));
            for (const linked of [0, 1]) {
                Mixer.set("/output/1/link", linked);
                compare(text(2, 0), "Main");
                // Nothing under or over anything else
                const badge = findChild(pair(2, 0), "roleBadge"), level = findChild(strip(2, 0), "level");
                const top = badge.mapToItem(pair(2, 0), 0, 0).y;
                verify(top >= level.y + level.height && top + badge.height <= pair(2, 0).height);
            }
            Mixer.set("/input/1/link", 1); // the first strip stands for both
            verify(findChild(strip(0, 0), "talkBadge"));
            Mixer.setTalkInput(-1);
            tryVerify(() => !findChild(strip(0, 0), "talkBadge"));
        }

        function test_aQuietMainIsExplained_data() { return test_lowWindow_data(); }
        function test_aQuietMainIsExplained(data) {
            Look.theme = data.tag;
            assign();
            const lights = () => findChild(pair(2, 0), "lights").texts.join(" ");
            compare(lights(), "");
            Mixer.set("/master/dim", 1);
            compare(lights(), "Dim");
            Mixer.set("/master/mono", 1);
            Mixer.set("/master/speakerB", 1);
            compare(lights(), "Dim Mono B");
            verify(!findChild(pair(2, 1), "lights"));
            const row = findChild(pair(2, 0), "badges");
            for (const width of [640, 1300]) { // the narrowest strips there are
                main.width = width;
                waitForRendering(main.contentItem);
                verify(row.width <= pair(2, 0).width - 4, row.width + " in " + pair(2, 0).width);
            }
            Mixer.set("/master/dim", 0);
            compare(lights(), "Mono B");
            keyClick("c");
            compare(findChild(child("panel"), "barLights").texts.join(" "), "Mono B");
            Mixer.set("/master/mono", 0);
            Mixer.set("/master/speakerB", 0);
            // Talkback dims Main, too.
            keyPress(Qt.Key_T);
            compare(lights(), "Dim");
            keyRelease(Qt.Key_T);
        }

        // Setting the roles must not make a common window scroll.
        function test_roomForTheBadges_data() { return test_lowWindow_data(); }
        function test_roomForTheBadges(data) {
            Look.theme = data.tag;
            main.width = 1280;
            main.height = 720;
            assign();
            waitForRendering(main.contentItem);
            compare(mixer().maxScrollY, 0);
            for (const linked of [0, 1]) {
                Mixer.set("/input/1/link", linked);
                waitForRendering(main.contentItem, 100);
                for (const [row, channel] of [[0, 0], [0, 1], [1, 0], [2, 0], [2, 2], [2, 4], [2, 6]])
                    verify(findChild(strip(row, channel), "fader").travel >= 80, row + "/" + channel);
                // The microphone's is like the others, and its badge covers nothing else.
                const mic = strip(0, 1), badge = findChild(mic, "talkBadge"), fader = findChild(mic, "fader");
                const x = badge.mapToItem(fader, 0, 0).x, y = badge.mapToItem(fader, 0, 0).y;
                verify(x >= 0 && x + badge.width <= fader.width && y >= 0);
                compare(fader.travel, findChild(strip(0, 4), "fader").travel);
            }
        }

        // --- The strips' menu

        function entries() {
            const menu = mixer().stripMenu, all = [];
            for (let i = 0; i < menu.count; ++i)
                if (menu.itemAt(i).visible && menu.itemAt(i).text)
                    all.push(menu.itemAt(i));
            return all;
        }
        function openMenu(row, channel) {
            mouseClick(findChild(strip(row, channel), "name"), 10, 5, Qt.RightButton);
            tryCompare(mixer().stripMenu, "opened", true);
            waitForRendering(main.contentItem, 100);
        }
        function closeMenu() {
            keyClick(Qt.Key_Escape);
            tryCompare(mixer().stripMenu, "visible", false);
        }
        function entry(text) { return entries().find(entry => entry.text === text); }
        function chosen() { return entries().filter(entry => entry.chosen).map(entry => entry.text).join(); }

        function test_menuOfAnOutput() {
            openMenu(2, 5);
            compare(entries().map(entry => entry.text).join(), "Reset to 0 dB,Rename,Hide,Fader group,None,Main,Speaker B,Phones 1,Phones 2,Phones 3,Phones 4,Learn MIDI for the fader");
            verify(findChild(mixer().stripMenu.contentItem, "useAs").visible);
            compare(entry("Speaker B").note, "Receives the Main mix when enabled, otherwise silent");
            compare(chosen(), "None");
            const menu = mixer().stripMenu;
            const bottom = menu.contentItem.mapToItem(main.contentItem, 0, menu.contentItem.height).y;
            verify(bottom <= main.height && menu.contentItem.contentHeight <= menu.contentItem.height + 0.5);
            mouseClick(entry("Main"));
            tryCompare(Mixer, "mainPair", 2);
            wait(250);
            openMenu(2, 4); // the other of the two
            compare(chosen(), "Main");
            mouseClick(entry("Phones 3"));
            tryVerify(() => Mixer.phonesPairs[2] === 2);
            compare(Mixer.mainPair, -1);
            wait(250);
            openMenu(2, 4);
            compare(chosen(), "Phones 3");
            for (let i = 0; i < 5; ++i) // Reset, Rename, Hide, Fader group, None: the heading is none
                keyClick(Qt.Key_Down);
            keyClick(Qt.Key_Return);
            tryVerify(() => Mixer.phonesPairs[2] === -1);
        }

        function test_menuOfAnInput() {
            openMenu(0, 3);
            compare(entries().map(entry => entry.text).join(), "Reset to 0 dB,Rename,Hide,Fader group,Mute group,Solo group,Use as talkback mic,Learn MIDI for the fader");
            compare(chosen(), "");
            mouseClick(entry("Use as talkback mic"));
            tryCompare(Mixer, "talkInput", 3);
            wait(250);
            openMenu(0, 2);
            compare(chosen(), "");
            closeMenu();
            openMenu(0, 3);
            compare(chosen(), "Use as talkback mic");
            closeMenu();
            Mixer.set("/input/3/link", 1);
            openMenu(0, 2);
            compare(chosen(), "Use as talkback mic");
            mouseClick(entry("Use as talkback mic"));
            tryCompare(Mixer, "talkInput", -1);
        }

        function test_menuOfAPlayback() {
            openMenu(1, 3);
            compare(entries().map(entry => entry.text).join(), "Reset to 0 dB,Rename,Hide,Fader group,Mute group,Solo group,Learn MIDI for the fader");
            closeMenu();
        }
    }
}
