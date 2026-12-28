// SPDX-License-Identifier: GPL-2.0-or-later
// The size of everything in the window, and fullscreen.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Zoom"

    function cleanup() {
        Look.sizing = "traditional";
        Look.zoom = 100;
        Rig.stop();
        tryCompare(Mixer, "connected", false);
        Mixer.selectedPair = 0;
    }
    function resize(width, height) {
        main.width = width;
        main.height = height;
        waitForRendering(main.contentItem, 200);
    }

    function test_traditionalIsOne() {
        compare(main.zoom, 1);
        compare(Theme.zoom, 1);
        resize(2400, 1400);
        compare(main.zoom, 1);
        compare(child("stage").width, 2400);
    }

    function test_scaledShowsAll_data() {
        return [
            { tag: "small", width: 900, height: 600 },
            { tag: "wide", width: 2400, height: 700 },
            { tag: "large", width: 2400, height: 1400 }
        ];
    }
    function test_scaledShowsAll(data) {
        resize(data.width, data.height);
        Look.sizing = "scaled";
        waitForRendering(main.contentItem, 200);
        compare(mixer().maxScrollX, 0);
        compare(mixer().maxScrollY, 0);
        compare(Theme.zoom, main.zoom);
        const stage = child("stage");
        near(stage.width * stage.scale, data.width);
        near(stage.height * stage.scale, data.height);
        // It is as large as that allows.
        verify(main.zoom === 3 || mixer().fitWidth + child("panel").width > stage.width * 0.99
               || mixer().fitHeight + 80 > stage.height * 0.99, main.zoom);
    }
    function test_fewerRowsAreLarger() {
        resize(2400, 700);
        Look.sizing = "scaled";
        const before = main.zoom;
        mixer().toggleRow(1);
        tryVerify(() => main.zoom > before);
    }

    // The handle stays under the pointer.
    function test_dragAtTwice() {
        resize(1600, 1300);
        Look.zoom = 200;
        Look.sizing = "zoom";
        compare(main.zoom, 2);
        waitForRendering(main.contentItem, 200);
        Mixer.set("/input/1/send/1/level", 0.5);
        const fader = control(0, 0, "fader");
        wait(300);
        const before = fader.position, travel = fader.travel * 2;
        const at = fader.mapToItem(main.contentItem, fader.width / 2, fader.height / 2);
        mousePress(main.contentItem, at.x, at.y);
        mouseMove(main.contentItem, at.x, at.y - 20);
        const moved = fader.position - before;
        mouseRelease(main.contentItem, at.x, at.y - 20);
        verify(Math.abs(moved - 20 / travel) < 0.01, moved + " of " + 20 / travel);
    }

    function test_menuStaysInside_data() {
        return [{ tag: "half", zoom: 50 }, { tag: "one", zoom: 100 }, { tag: "twice", zoom: 200 }];
    }
    function test_menuStaysInside(data) {
        resize(1300, 900);
        Look.zoom = data.zoom;
        Look.sizing = "zoom";
        waitForRendering(main.contentItem, 200);
        const menu = mixer().stripMenu;
        mouseClick(main.contentItem, main.width * 0.6, main.height * 0.3, Qt.RightButton);
        tryCompare(menu, "opened", true);
        const ground = menu.background;
        const from = ground.mapToItem(main.contentItem, 0, 0), to = ground.mapToItem(main.contentItem, ground.width, ground.height);
        near((to.x - from.x) / ground.width, main.zoom);
        verify(from.x >= 0 && from.y >= 0 && to.x <= main.width && to.y <= main.height, from + " " + to);
        menu.close();
        tryCompare(menu, "visible", false);
    }

    function test_manyChannels() {
        Rig.stop();
        tryCompare(Mixer, "connected", false);
        Rig.startMadi();
        tryCompare(main, "ready", true);
        Look.sizing = "scaled";
        resize(640, 400);
        compare(main.zoom, 0.5);
        verify(mixer().maxScrollX > 0);
    }

    function test_keys() {
        resize(1600, 1000);
        keyClick(Qt.Key_Z);
        compare(Look.sizing, "scaled");
        const fitting = main.zoom;
        keyClick("+", Qt.ControlModifier);
        compare(Look.sizing, "zoom");
        verify(main.zoom > fitting && main.zoom <= fitting + 0.1001, main.zoom + " after " + fitting);
        keyClick("0", Qt.ControlModifier);
        compare(Look.sizing, "traditional");
        compare(main.zoom, 1);
        keyClick("-", Qt.ControlModifier);
        compare(main.zoom, 0.9);
        for (let i = 0; i < 9; ++i)
            keyClick("-", Qt.ControlModifier);
        compare(main.zoom, 0.5);
        keyClick(Qt.Key_Z);
        compare(Look.sizing, "scaled");
        keyClick(Qt.Key_Z);
        compare(Look.sizing, "traditional");
    }

    function test_fullscreen() {
        keyClick(Qt.Key_F11);
        tryCompare(main, "fullscreen", true);
        keyClick(",", Qt.ControlModifier);
        tryCompare(child("settingsPage"), "opacity", 1);
        verify(child("fullscreen").on);
        keyClick(Qt.Key_Escape); // first the page
        tryCompare(child("settingsPage"), "visible", false);
        verify(main.fullscreen);
        keyClick(Qt.Key_Escape);
        tryCompare(main, "fullscreen", false);
        compare(main.visibility, Window.Windowed);
        keyClick(Qt.Key_Escape);
        compare(main.visibility, Window.Windowed);
    }

    // That is what Esc is for then.
    function test_learningInFullscreen() {
        main.setFullscreen(true);
        tryCompare(main, "fullscreen", true);
        Mixer.learn("/master/dim");
        tryVerify(() => Rig.learning() !== "");
        tryCompare(child("learnBar"), "visible", true);
        keyClick(Qt.Key_Escape);
        tryVerify(() => Rig.learning() === "");
        verify(main.fullscreen);
        tryCompare(child("learnBar"), "visible", false);
        keyClick(Qt.Key_Escape);
        tryCompare(main, "fullscreen", false);
    }
}
