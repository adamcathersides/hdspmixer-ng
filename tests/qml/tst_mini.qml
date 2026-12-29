// SPDX-License-Identifier: GPL-2.0-or-later
// The small window with only the control room.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Mini"

    readonly property Window small: main?.miniWindow ?? null
    function panel() { return findChild(small.contentItem, "miniPanel"); }
    function inPanel(name) { return findChild(panel(), name); }
    function open() {
        main.setMini(true);
        verify(main.mini && small.visible);
        tryCompare(small, "active", true);
        waitForRendering(small.contentItem, 200);
    }
    function setMain() {
        Mixer.setRole(0, "main");
        tryCompare(Mixer, "mainPair", 0);
    }

    function test_beside() {
        keyClick("n");
        verify(main.mini && main.visible && Mixer.metersWanted);
        compare(main.width, 1300);
        tryCompare(small, "width", Theme.panelWidth + 20);
        verify(child("miniButton").open);
        tryCompare(small, "active", true);
        keyClick("n");
        tryCompare(main, "mini", false);
        verify(main.visible && !small);

        main.requestActivate();
        tryCompare(main, "active", true);
        mouseClick(child("miniButton"));
        tryCompare(main, "mini", true);
        waitForRendering(small.contentItem, 200);
        wait(400); // no double-click
        mouseClick(inPanel("miniButton"));
        tryCompare(main, "mini", false);
    }
    // All of it is seen, with Main and without
    function test_height() {
        open();
        tryCompare(small, "height", small.fitHeight);
        compare(panel().maxScroll, 0);
        setMain();
        tryVerify(() => small.height === small.fitHeight && panel().maxScroll === 0);
    }
    function test_withoutTheOther() {
        setMain();
        open();
        main.close();
        verify(!main.visible && small.visible && !Mixer.metersWanted);
        mouseClick(inPanel("dim"));
        tryVerify(() => Rig.value("/master/dim") === 1);
        main.setMini(false); // or nothing would be left
        verify(main.visible);
        tryCompare(main, "mini", false);
        compare(main.width, 1300);
        compare(main.height, 800);
    }
    function test_closedByTheDesktop() {
        open();
        small.close();
        tryCompare(main, "mini", false);
        verify(main.visible);
        open(); // and again
    }
    function test_keysForTheOther() {
        open();
        main.close();
        keyClick("v");
        verify(main.visible && main.metersShown && main.mini);
        small.requestActivate();
        tryCompare(small, "active", true);
        keyClick("x");
        verify(main.matrixShown);
        small.requestActivate();
        tryCompare(small, "active", true);
        keyClick("k");
        verify(child("cardPage").open);
    }
    function test_monitor() {
        setMain();
        open();
        mouseClick(inPanel("dim"));
        tryVerify(() => Rig.value("/master/dim") === 1);
        keyClick("d");
        tryVerify(() => Rig.value("/master/dim") === 0);
    }
    // It ends with the window in which it is held.
    function test_talk() {
        setMain();
        Mixer.setTalkInput(0);
        tryCompare(Mixer, "talkInput", 0);
        open();
        keyPress("t");
        tryVerify(() => Rig.value("/talkback/on") === 1);
        keyRelease("t");
        tryVerify(() => Rig.value("/talkback/on") === 0);
        keyPress("t");
        tryVerify(() => Rig.value("/talkback/on") === 1);
        small.close();
        tryVerify(() => Rig.value("/talkback/on") === 0);
        tryCompare(main, "mini", false);
    }
    function test_mainLevel() {
        setMain();
        verify(!findChild(child("panel"), "mainLevels").visible); // the mixer has it
        Mixer.set("/output/1/level", 0.5);
        Mixer.set("/output/2/level", 0.5);
        open();
        verify(inPanel("mainLevels").visible && inPanel("mainLevelRight").visible);
        const slider = findChild(inPanel("mainLevel"), "slider");
        tryVerify(() => Math.abs(Rig.value("/output/1/level") - 0.5) < 1e-3);
        // A press alone, or two, change nothing.
        mouseClick(slider, 5, 5);
        mouseDoubleClickSequence(slider, 5, 5);
        wait(100);
        near(Rig.value("/output/1/level"), 0.5);
        mouseWheel(slider, slider.width / 2, 5, 0, -120);
        tryVerify(() => Rig.value("/output/1/level") < 0.49);
        near(Rig.value("/output/2/level"), 0.5);
        const before = Rig.value("/output/1/level");
        mousePress(slider, 60, 5);
        mouseMove(slider, 40, 5);
        verify(slider.dragging);
        mouseMove(slider, 30, 5);
        mouseRelease(slider, 30, 5);
        tryVerify(() => Rig.value("/output/1/level") < before - 0.05);
        const low = Rig.value("/output/1/level");
        keyClick(Qt.Key_Right);
        tryVerify(() => Rig.value("/output/1/level") > low);
        keyClick("z", Qt.ControlModifier);
        tryVerify(() => Math.abs(Rig.value("/output/1/level") - low) < 1e-3);

        Mixer.set("/output/1/link", 1);
        tryCompare(inPanel("mainLevelRight"), "visible", false);
        mouseWheel(slider, slider.width / 2, 5, 0, -120);
        tryVerify(() => Rig.value("/output/2/level") < 0.49);
    }
    // A drag follows the pointer whatever size either window has.
    function test_zoom() {
        setMain();
        Mixer.set("/output/1/level", 0.5);
        main.width = 700;
        Look.sizing = "scaled";
        tryVerify(() => Theme.zoom < 1);
        open();
        compare(small.zoom, 1);
        const slider = findChild(inPanel("mainLevel"), "slider");
        tryVerify(() => Math.abs(Rig.value("/output/1/level") - 0.5) < 1e-3);
        const from = slider.shownPosition;
        mousePress(slider, 100, 5);
        mouseMove(slider, 60, 5);
        near(slider.shownPosition, from - 40 / slider.travel);
        mouseRelease(slider, 60, 5);
        Look.sizing = "traditional";
        tryCompare(small, "width", Theme.panelWidth + 20);
        Look.zoom = 120;
        Look.sizing = "zoom";
        main.width = 1300;
        tryCompare(small, "width", Math.ceil((Theme.panelWidth + 20) * 1.2));
        Look.sizing = "traditional";
    }
    // Only in the window of what they are about
    function test_tips() {
        open();
        const button = inPanel("miniButton");
        Tips.showNow(button, "about it");
        tryCompare(findChild(small.contentItem, "tip"), "opacity", 1);
        verify(!child("tip").visible);
        Tips.hideAny();
    }
    function test_learning() {
        setMain();
        open();
        main.close();
        Mixer.learn("/master/dim");
        tryCompare(main, "visible", true);
        Mixer.midi.dismiss();
    }
    function test_serviceGone() {
        open();
        Rig.setPresent(false);
        tryCompare(findChild(small.contentItem, "miniMessage"), "visible", true);
        verify(main.mini);
        Rig.setPresent(true);
        tryCompare(main, "ready", true);
        verify(panel().visible);
    }
}
