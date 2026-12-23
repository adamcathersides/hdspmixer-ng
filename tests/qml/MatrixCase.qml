// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests of the matrix share.
import QtQuick
import QtTest
import Hdspmixer
import Rig

TestCase {
    required property MatrixView view
    required property Item elsewhere

    name: "MatrixView"
    when: windowShown

    readonly property MatrixCells cells: view.cells
    readonly property MatrixItem matrix: view.cells.matrix

    function init() {
        failOnWarning(/.?/);
        view.width = 1300;
        view.height = 700;
        view.visible = true;
        Rig.start();
        tryCompare(Mixer, "connected", true);
        tryCompare(matrix, "rows", 52);
        Mixer.selectedPair = 0;
        view.scrollX = view.scrollY = 0;
        cells.focusRow = cells.focusColumn = 0;
        Tips.hideAny();
        mouseMove(elsewhere, 1, 1);
        elsewhere.forceActiveFocus();
        cells.letGo();
        tryVerify(() => !cells.scroll.wheeling);
        wait(Application.styleHints.mouseDoubleClickInterval + 50); // no double-click goes on
    }
    function cleanup() {
        mouseRelease(elsewhere);
        Rig.stop();
        tryCompare(Mixer, "connected", false);
    }

    // --- Helpers. Rows count through both kinds of source.

    function level(row, column) { return Mixer.cell(row < 26 ? 0 : 1, row % 26, column); }
    function setLevel(row, column, gain) { Mixer.setCell(row < 26 ? 0 : 1, row % 26, column, gain); }
    function db(gain) { return 20 * Math.log10(gain); }
    // A cell's middle, or beside it
    function at(row, column, dx = 0, dy = 0) {
        return cells.mapFromItem(matrix, matrix.columnX(column) + matrix.cellSize.width / 2 + dx,
                                 matrix.rowY(row) + matrix.cellSize.height / 2 + dy);
    }
    function press(row, column, dx, dy) {
        const p = at(row, column, dx, dy);
        mousePress(cells, p.x, p.y);
    }
    function move(row, column, dx, dy) {
        const p = at(row, column, dx, dy);
        mouseMove(cells, p.x, p.y);
    }
    function release(row, column, dx, dy) {
        const p = at(row, column, dx, dy);
        mouseRelease(cells, p.x, p.y);
    }
    function click(row, column) {
        press(row, column);
        release(row, column);
    }
    function wheel(row, column, delta, modifiers = Qt.NoModifier) {
        const p = at(row, column);
        if (!cells.dragging)
            mouseMove(cells, p.x, p.y);
        mouseWheel(cells, p.x, p.y, 0, delta, Qt.NoButton, modifiers);
    }
    function type(text) {
        for (const c of text)
            keyClick(c);
    }
    function near(actual, expected, margin = 1e-6) {
        verify(Math.abs(actual - expected) < margin, actual + " is not " + expected);
    }
    // Every cell of the mix, to be compared
    function mix() {
        const all = [];
        for (let row = 0; row < matrix.rows; ++row)
            for (let column = 0; column < matrix.columns; ++column)
                all.push(Mixer.cell(row < matrix.inputRows ? 0 : 1, row % matrix.inputRows, column));
        return all;
    }
    function takeFocus() {
        cells.forceActiveFocus(Qt.TabFocusReason);
        verify(cells.activeFocus);
    }
    function shownInView(row, column) {
        const p = at(row, column);
        const q = view.mapFromItem(cells, p.x, p.y);
        const left = view.mapFromItem(cells, 0, 0);
        return q.x > left.x && q.y > left.y && q.x < left.x + cells.width && q.y < left.y + cells.height;
    }
}
