// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests of talkback share.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    readonly property Component otherWindow: Component {
        Window {
            width: 100
            height: 100
            visible: true
        }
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

    // What ends a talk while it is held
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
}
