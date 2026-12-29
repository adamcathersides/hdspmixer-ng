// SPDX-License-Identifier: GPL-2.0-or-later
// The Talk button and its key, held in all ways: a microphone is open meanwhile.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    Component {
        id: otherWindow
        Window {
            width: 100
            height: 100
            visible: true
        }
    }

    WindowCase {
        name: "Talkback"

        // Main, Speaker B, one pair of phones, and a microphone
        function assign() {
            Mixer.setRole(0, "main");
            Mixer.setRole(1, "speakerB");
            Mixer.setRole(2, "phones1");
            Mixer.setTalkInput(1);
            tryCompare(Mixer, "talkInput", 1);
            waitForRendering(main.contentItem);
        }

        function onAtService(path) { return Rig.value(path) === 1; }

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
    }
}
