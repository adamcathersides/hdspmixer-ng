// SPDX-License-Identifier: GPL-2.0-or-later
// The window as small as the control room.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Mini"

    function panel() { return child("panel"); }
    function level(name) { return findChild(panel(), name); }
    function mini() {
        main.setMini(true);
        verify(main.mini);
        waitForRendering(main.contentItem, 100);
    }
    function setMain() {
        Mixer.setRole(0, "main");
        tryCompare(Mixer, "mainPair", 0);
    }

    function test_thereAndBack() {
        panel().expanded = false;
        keyClick("n");
        verify(main.mini && panel().expanded && panel().visible);
        tryCompare(main, "width", Theme.panelWidth + 20);
        compare(panel().width, main.width);
        tryVerify(() => main.height === main.miniHeight || main.height === Screen.desktopAvailableHeight);
        verify(!mixer().visible && !child("title").visible && !Mixer.metersWanted);
        keyClick("n");
        verify(!main.mini && !panel().expanded && mixer().visible && Mixer.metersWanted);
        compare(main.width, 1300);
        compare(main.height, 800);
        verify(mixer().activeFocus);

        panel().expanded = true;
        waitForRendering(main.contentItem, 100);
        mouseClick(child("miniButton"));
        tryCompare(main, "mini", true);
        waitForRendering(main.contentItem, 100);
        wait(400); // no double-click
        mouseClick(child("miniButton"));
        tryCompare(main, "mini", false);
        compare(main.width, 1300);
    }
    // All of it is seen, with Main and without
    function test_height() {
        mini();
        tryCompare(main, "height", main.miniHeight);
        compare(panel().maxScroll, 0);
        setMain();
        tryVerify(() => main.height === main.miniHeight && panel().maxScroll === 0);
    }
    function test_views() {
        main.showView("matrix");
        mini();
        verify(!child("matrix").visible);
        main.setMini(false);
        verify(child("matrix").visible && main.matrixShown);
        mini();
        keyClick("v");
        verify(!main.mini && main.metersShown);
        mini();
        keyClick("k");
        verify(!main.mini && child("cardPage").open);
        mini(); // closes the page
        verify(!child("cardPage").open);
    }
    // Keys whose effect nobody would see
    function test_keys() {
        mini();
        const sizing = Look.sizing;
        for (const key of ["1", "2", "s", "z", "c"])
            keyClick(key);
        keyClick("+", Qt.ControlModifier);
        verify(main.mini && panel().expanded && mixer().rows[0].expanded && mixer().rows[1].expanded);
        verify(!Look.perStripOutputs);
        compare(Look.sizing, sizing);
    }
    function test_monitor() {
        setMain();
        mini();
        mouseClick(findChild(panel(), "dim"));
        tryVerify(() => Rig.value("/master/dim") === 1);
        keyClick("d");
        tryVerify(() => Rig.value("/master/dim") === 0);
    }
    function test_mainLevel() {
        verify(!level("mainLevels").visible);
        setMain();
        verify(!level("mainLevels").visible); // in the full window
        Mixer.set("/output/1/level", 0.5);
        Mixer.set("/output/2/level", 0.5);
        mini();
        verify(level("mainLevels").visible && level("mainLevelRight").visible);
        const slider = findChild(level("mainLevel"), "slider");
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

        Mixer.set("/output/1/link", 1);
        tryCompare(level("mainLevelRight"), "visible", false);
        mouseWheel(slider, slider.width / 2, 5, 0, -120);
        tryVerify(() => Rig.value("/output/2/level") < 0.49);
    }
    function test_fullscreen() {
        main.setFullscreen(true);
        tryCompare(main, "fullscreen", true);
        wait(300);
        mini();
        tryCompare(main, "fullscreen", false);
        tryCompare(main, "width", Theme.panelWidth + 20);
        main.setMini(false);
        compare(main.width, 1300);
        mini();
        keyClick(Qt.Key_F11);
        verify(!main.mini);
        tryCompare(main, "fullscreen", true);
    }
    function test_maximized() {
        main.showMaximized();
        tryCompare(main, "visibility", Window.Maximized);
        wait(300); // for the desktop, if there is one
        mini();
        tryCompare(main, "visibility", Window.Windowed);
        tryCompare(main, "width", Theme.panelWidth + 20);
        wait(300);
        compare(main.width, Theme.panelWidth + 20);
        main.setMini(false);
        tryCompare(main, "visibility", Window.Maximized);
        wait(300);
        main.showNormal();
        tryVerify(() => !main.sizeLost && main.width === 1300 && main.height === 800);
        wait(300);
        compare(main.width, 1300);
    }
    function test_zoom() {
        Look.zoom = 120;
        Look.sizing = "zoom";
        mini();
        compare(Theme.zoom, 1.2);
        tryCompare(main, "width", Math.ceil((Theme.panelWidth + 20) * 1.2));
        main.setMini(false);
        compare(main.width, 1300);
        compare(Theme.zoom, 1.2);
        Look.sizing = "scaled";
        mini();
        verify(Theme.zoom >= 1);
        main.setMini(false);
        Look.sizing = "traditional";
    }
    function test_learning() {
        setMain();
        mini();
        Mixer.learn("/master/dim");
        tryCompare(main, "mini", false);
        Mixer.midi.dismiss();
    }
    function test_serviceGone() {
        mini();
        Rig.setPresent(false);
        tryCompare(child("message"), "visible", true);
        verify(main.mini);
        keyClick("n");
        verify(!main.mini);
        Rig.setPresent(true);
        tryCompare(main, "ready", true);
    }
    // It starts in full, with the size from before.
    function test_memory() {
        let window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
        tryCompare(window, "wasReady", true);
        window.width = 700;
        window.height = 500;
        wait(50);
        window.setMini(true);
        wait(50);
        window.close();
        window.destroy();
        wait(0);
        window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
        verify(!window.mini);
        compare(window.width, 700);
        compare(window.height, 500);
    }
}
