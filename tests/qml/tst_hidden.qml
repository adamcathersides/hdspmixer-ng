// SPDX-License-Identifier: GPL-2.0-or-later
// Channels that are hidden: in the mixer, in the matrix and for the next time.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Hidden"

    function row(i) { return mixer().rows[i]; }
    function count(i) { return findChild(row(i), "hiddenChannels"); }
    function menu() { return mixer().stripMenu; }
    // The strip of a channel, wherever its pair is now
    function shownStrip(i, channel) { return mixer().stripOf(i, channel); }
    function openMenu(i, channel) {
        tryVerify(() => shownStrip(i, channel) !== null);
        waitForRendering(main.contentItem, 100);
        const name = findChild(shownStrip(i, channel), "name");
        mouseClick(name, name.width / 2, name.height / 2, Qt.RightButton);
        tryCompare(menu(), "opened", true);
    }
    function pick(i, channel, text) {
        openMenu(i, channel);
        choose(menu(), text);
    }

    function test_hideAndShow() {
        const width = pair(0, 0).width;
        verify(!count(0).visible);
        pick(0, 3, "Hide"); // one of the pair hides both
        compare(Mixer.inputs.hiddenPairs, [1]);
        compare(row(0).shown.length, 12);
        compare(row(1).shown.length, 13);
        compare(shownStrip(0, 2), null);
        compare(pair(0, 1).stripOf(0).strip.channel, 4);
        compare(count(0).text, "+2");
        verify(count(0).visible && !count(1).visible);
        verify(!menu().visible);

        // The next one moves the fader of its own channel.
        wait(600); // the wheel rests after a change
        const fader = findChild(pair(0, 1).stripOf(0), "fader"), before = Rig.value("/input/5/send/1/level");
        const others = [3, 4, 6].map(ch => Rig.value("/input/" + ch + "/send/1/level")).join();
        mouseWheel(fader, fader.width / 2, fader.height / 2, 0, before > 0.5 ? -120 : 120);
        tryVerify(() => Rig.value("/input/5/send/1/level") !== before);
        compare([3, 4, 6].map(ch => Rig.value("/input/" + ch + "/send/1/level")).join(), others);

        mouseClick(count(0));
        tryCompare(row(0), "revealed", true);
        compare(row(0).shown.length, 13);
        tryVerify(() => pair(0, 1) !== null);
        fuzzyCompare(pair(0, 1).opacity, 0.45, 0.01);
        compare(pair(0, 0).opacity, 1);
        wait(600); // no double-click
        mouseClick(count(0));
        tryCompare(row(0), "revealed", false);
        wait(600);
        mouseClick(count(0));
        pick(0, 2, "Show");
        compare(Mixer.inputs.hiddenPairs, []);
        compare(row(0).revealed, false);
        verify(!count(0).visible);
        compare(pair(0, 1).width, width);
    }

    // The room goes to the strips once no row needs it.
    function test_room() {
        const width = pair(0, 0).width;
        for (const i of [0, 1, 2])
            for (let p = 6; p < 13; ++p)
                Mixer.setPairHidden(i, p, true);
        tryVerify(() => pair(0, 0) && pair(0, 0).width > width);
        compare(mixer().maxScrollX, 0);
    }

    // The right button selects it. Once it is hidden, the mix from before is back.
    function test_output() {
        Mixer.selectedPair = 1;
        const before = Rig.value("/output/5/level");
        pick(2, 4, "Hide");
        compare(Mixer.selectedPair, 1);
        compare(Mixer.outputs.hiddenPairs, [2]);
        compare(Rig.value("/output/5/level"), before);
    }

    function test_oneIsLeft() {
        for (let p = 1; p < 13; ++p)
            Mixer.setPairHidden(0, p, true);
        openMenu(0, 0);
        verify(!entry(menu(), "Hide").enabled);
        menu().close();
        tryCompare(menu(), "visible", false);
    }

    function test_soloIsSaid() {
        Mixer.setPairHidden(1, 2, true);
        const plain = count(1).background.color.toString();
        verify(!Mixer.playbacks.hiddenSoloed);
        Mixer.set("/playback/6/solo", 1);
        tryCompare(Mixer.playbacks, "hiddenSoloed", true);
        compare(count(1).background.color, Theme.solo);
        verify(!Mixer.inputs.hiddenSoloed);
        Mixer.set("/playback/6/solo", 0);
        tryCompare(Mixer.playbacks, "hiddenSoloed", false);
        compare(count(1).background.color.toString(), plain);
    }

    function test_arrowsPassOver() {
        Mixer.setPairHidden(0, 1, true);
        Mixer.setPairHidden(0, 0, true);
        Mixer.setPairHidden(0, 12, true);
        verify(mixer().focusControl(0, 4, 4));
        const at = () => mixer().placeOf(mixer().focusItem)?.channel ?? -1;
        tryVerify(() => at() === 4);
        keyClick(Qt.Key_Left);
        compare(at(), 4); // nothing before it
        Mixer.setPairHidden(0, 3, true);
        verify(mixer().focusControl(0, 5, 4));
        keyClick(Qt.Key_Right);
        tryVerify(() => at() === 8);
        keyClick(Qt.Key_Left);
        tryVerify(() => at() === 5);
        verify(mixer().focusControl(0, 23, 4));
        keyClick(Qt.Key_Right);
        compare(at(), 23);
        // From another row, to the nearest
        verify(mixer().focusControl(1, 0, 4));
        keyClick(Qt.Key_Up, Qt.ControlModifier);
        tryVerify(() => at() === 4);
    }

    function test_keyboardLetsGo() {
        verify(mixer().focusControl(0, 2, 4));
        keyClick(Qt.Key_Menu);
        tryCompare(menu(), "opened", true);
        entry(menu(), "Hide").triggered();
        menu().close();
        tryCompare(row(0).shown, "length", 12);
        verify(mixer().placeOf(mixer().focusItem) === null);
        const before = Rig.value("/input/3/send/1/level");
        keyClick(Qt.Key_PageDown);
        wait(50);
        compare(Rig.value("/input/3/send/1/level"), before);
        keyClick(Qt.Key_Right); // the keyboard goes on beside it
        tryVerify(() => mixer().placeOf(mixer().focusItem)?.channel === 4);
    }

    function test_matrix() {
        Mixer.setPairHidden(0, 1, true);
        Mixer.setPairHidden(1, 0, true);
        Mixer.setPairHidden(1, 12, true);
        Mixer.setPairHidden(2, 1, true);
        main.matrixShown = true;
        const view = child("matrix"), cells = view.cells, m = cells.matrix;
        tryCompare(view, "visible", true);
        compare(m.shownColumns, 24);
        verify(!view.columnHeader(2).visible && view.columnHeader(4).visible);
        verify(!view.rowHeader(3).visible && view.rowHeader(4).visible);
        verify(!view.rowHeader(26).visible && view.rowHeader(28).visible);
        // Places and numbers
        compare(m.columnAt(m.columnX(4) + 5), 4);
        compare(m.columnAt(m.columnX(1) + 5), 1);
        compare(m.columnX(4) - m.columnX(0), 2 * (m.cellSize.width + 1) + m.pairGap);
        compare(m.rowAt(m.rowY(4) + 5), 4);
        compare(m.rowAt(m.rowY(28) + 5), 28);
        compare(view.columnHeader(4).x, m.x + m.columnX(4));
        compare(m.height, m.rowY(49) + m.cellSize.height);

        // A click changes the cell that is under it.
        const was = Mixer.cell(0, 4, 4), beside = Mixer.cell(0, 2, 2);
        const p = cells.mapFromItem(m, m.columnX(4) + 10, m.rowY(4) + 10);
        mouseClick(cells, p.x, p.y);
        tryVerify(() => Mixer.cell(0, 4, 4) !== was);
        compare(Mixer.cell(0, 2, 2), beside);

        // Keys pass over what is hidden.
        cells.focusRow = 1;
        cells.focusColumn = 1;
        keyClick(Qt.Key_Down);
        compare(cells.focusRow, 4);
        keyClick(Qt.Key_Right);
        compare(cells.focusColumn, 4);
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Left);
        compare([cells.focusRow, cells.focusColumn], [1, 1]);
        cells.focusRow = 49;
        keyClick(Qt.Key_Down);
        compare(cells.focusRow, 49); // the last one shown

        Mixer.setPairHidden(2, 1, false);
        tryCompare(m, "shownColumns", 26);
        compare(view.columnHeader(4).x, m.x + m.columnX(4));
        verify(view.columnHeader(2).visible);
    }

    function test_memory() {
        const memory = Rig.newMemory();
        let window = createTemporaryObject(mainComponent, null, { memory: memory });
        tryCompare(window, "wasReady", true);
        Mixer.setPairHidden(0, 4, true);
        compare(memory.hiddenStrips.length, 1);
        window.close();
        window.destroy();
        wait(0);
        Mixer.hiddenStrips = [];
        window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
        compare(Mixer.inputs.hiddenPairs, [4]);
    }
}
