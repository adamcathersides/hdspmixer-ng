// SPDX-License-Identifier: GPL-2.0-or-later
// The view with large meters.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Meters"

    function meters() { return child("meters"); }
    function channel(row, ch) { return meters().rowOf(row).channelOf(ch); }
    function part(row, ch, name) { return findChild(channel(row, ch), name); }
    function show() {
        main.showView("meters");
        tryCompare(meters(), "visible", true);
        waitForRendering(main.contentItem, 100);
    }

    function test_views() {
        keyClick("v");
        verify(main.metersShown && meters().visible && meters().activeFocus);
        verify(!mixer().visible && !child("matrix").visible);
        verify(Mixer.metersWanted);
        compare(child("title").text, "Meters");
        verify(child("showMeters").on && !child("showMixer").on && !child("showMatrix").on);
        keyClick("x");
        verify(main.matrixShown && !main.metersShown && !meters().visible);
        mouseClick(child("showMeters"));
        verify(main.metersShown && !main.matrixShown);
        keyClick("v");
        verify(!main.metersShown && mixer().visible && mixer().activeFocus);
        keyClick("v");
        keyClick("m");
        verify(!main.metersShown && mixer().visible);
    }
    function test_channels() {
        show();
        for (const [row, ch] of [[0, 0], [0, 5], [1, 25], [2, 3]]) {
            compare(part(row, ch, "name").text, strip(row, ch).title);
            compare(part(row, ch, "meter").index, control(row, ch, "meter").index);
        }
        verify(part(0, 0, "meter").height > control(0, 0, "meter").height);
        Mixer.set("/input/1/link", 1);
        tryCompare(channel(0, 0), "stereo", true);
        tryVerify(() => channel(0, 1) === channel(0, 0));
        compare(channel(0, 0).text, strip(0, 0).title);
        verify(findChild(findChild(channel(0, 0), "second"), "meter").index !== part(0, 0, "meter").index);
    }
    function test_marks() {
        show();
        verify(!part(0, 2, "muted").visible && !part(0, 2, "soloed").visible);
        Mixer.set("/input/3/mute", 1);
        tryCompare(part(0, 2, "muted"), "visible", true);
        tryVerify(() => !channel(0, 2).audible);
        Mixer.set("/input/3/mute", 0);
        tryCompare(part(0, 2, "muted"), "visible", false);
        Mixer.set("/input/4/solo", 1);
        tryCompare(part(0, 3, "soloed"), "visible", true);
        verify(!channel(0, 2).audible); // as in the mixer
    }
    // Pressing, dragging, the wheel and digits: no level changes.
    function test_changesNothing() {
        const paths = ["input", "playback"].map(kind => "/" + kind + "/1/send/1/level").concat(["/output/1/level", "/input/1/mute", "/input/1/solo"]);
        const before = paths.map(path => Rig.value(path)).join();
        show();
        for (const row of [0, 1, 2]) {
            const all = channel(row, 0);
            mousePress(all, all.width / 2, all.height / 2);
            mouseMove(all, all.width / 2, all.height / 4);
            mouseRelease(all, all.width / 2, all.height / 4);
            mouseClick(all, all.width / 2, all.height - 8);
            mouseDoubleClickSequence(all, all.width / 2, all.height / 2);
            mouseWheel(all, all.width / 2, all.height / 2, 0, 120);
        }
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Space);
        wait(200);
        compare(paths.map(path => Rig.value(path)).join(), before);
    }
    function test_rows() {
        show();
        const height = meters().rowHeight;
        keyClick("2");
        tryCompare(meters().rows, "length", 2);
        compare(meters().rowOf(1), null);
        verify(meters().rowHeight > 1.4 * height);
        keyClick("1");
        keyClick("3");
        tryCompare(child("allFolded"), "visible", true);
        keyClick("1");
        keyClick("2");
        keyClick("3");
        tryCompare(meters().rows, "length", 3);
        compare(meters().rowHeight, height);
    }
    function test_hidden() {
        show();
        const width = meters().pairWidth;
        for (const row of [0, 1, 2])
            for (const pair of [4, 5, 6, 7])
                Mixer.setPairHidden(row, pair, true);
        tryVerify(() => meters().pairWidth > width);
        tryVerify(() => channel(0, 16) !== null);
        compare(channel(0, 16).strip.channel, 16);
        compare(channel(0, 8), null);
    }
    function test_narrow() {
        main.width = 700;
        show();
        verify(meters().maxScrollX > 0);
        meters().scrollX = meters().maxScrollX;
        waitForRendering(main.contentItem, 100);
        const last = channel(0, 25);
        verify(last.mapToItem(meters(), last.width, 0).x <= meters().width);
        main.width = 1300;
        tryCompare(meters(), "scrollX", 0);
    }
    function test_memory() {
        let window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
        tryCompare(window, "wasReady", true);
        window.showView("meters");
        window.close();
        window.destroy();
        wait(0);
        window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
        verify(window.metersShown && !window.matrixShown);
    }
}
