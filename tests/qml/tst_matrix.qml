// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    width: 1300
    height: 700

    MatrixView {
        id: view
        canDraw: true // the tests look at what happens, not at the picture
        width: 1300
        height: 700
    }
    // Somewhere else in the window
    Rectangle {
        id: elsewhere
        y: 690
        width: 20
        height: 10
        MouseArea {
            anchors.fill: parent
            onPressed: parent.forceActiveFocus(Qt.MouseFocusReason)
        }
    }

    TestCase {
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

        // --- Looks

        function test_headers() {
            Mixer.rename(0, 0, "Vox");
            Mixer.rename(1, 0, "DAW L");
            Mixer.rename(2, 5, "Phones 1 R");
            compare(view.rowHeader(0).text, "Vox");
            compare(view.rowHeader(26).text, "DAW L");
            compare(view.columnHeader(5).text, "Phones 1 R");
            verify(!view.columnHeader(5).truncated);
            verify(Qt.colorEqual(view.columnHeader(5).hue, Theme.hue(2)));
        }

        function test_headersStayWhenScrolled() {
            view.width = 700;
            verify(view.maxScrollX > 0 && view.maxScrollY > 0);
            const line = (item, x, y) => item.mapToItem(view, x, y);
            const column = view.columnHeader(20), row = view.rowHeader(40);
            const y = line(column, 0, 0).y, x = line(row, 0, 0).x;
            for (const [scrollX, scrollY] of [[0, 0], [view.maxScrollX, view.maxScrollY], [50, 300]]) {
                view.scrollX = scrollX;
                view.scrollY = scrollY;
                compare(line(column, 0, 0).y, y);
                compare(line(row, 0, 0).x, x);
                compare(line(column, 0, 0).x, line(matrix, matrix.columnX(20), 0).x);
                compare(line(row, 0, 0).y, line(matrix, 0, matrix.rowY(40)).y);
            }
            // The last cell can be reached
            view.scrollX = view.maxScrollX;
            view.scrollY = view.maxScrollY;
            verify(shownInView(51, 25));
        }

        function test_longNames() {
            Mixer.rename(0, 3, "A very long name of an input channel that never ends");
            Mixer.rename(2, 3, "A very long name of an output channel that never ends");
            waitForRendering(view);
            verify(view.rowHeader(3).truncated && view.columnHeader(3).truncated);
            verify(cells.height > 400 && cells.width > 1000);
            Mixer.rename(2, 3, "Speakers B Right");
            verify(!view.columnHeader(3).truncated);
        }

        function test_fillsAWideWindow() {
            const before = matrix.cellSize.width;
            view.width = 1900;
            verify(matrix.cellSize.width > before);
            compare(view.maxScrollX, 0);
        }

        function test_crosshair() {
            move(3, 4);
            tryVerify(() => view.rowHeader(3).hot && view.columnHeader(4).hot);
            verify(!view.rowHeader(4).hot && !view.columnHeader(5).hot);
            mouseMove(elsewhere, 1, 1);
            tryVerify(() => !view.rowHeader(3).hot && !view.columnHeader(4).hot);
        }

        function test_selectingAMix() {
            verify(view.columnHeader(0).selected && view.columnHeader(1).selected && !view.columnHeader(4).selected);
            const before = mix();
            mouseClick(view.columnHeader(5));
            compare(Mixer.selectedPair, 2);
            verify(view.columnHeader(4).selected && !view.columnHeader(0).selected);
            compare(mix(), before);
        }

        function test_linksShow() {
            verify(!view.rowHeader(2).linked && !view.columnHeader(4).linked);
            Mixer.set("/input/3/link", 1);
            Mixer.set("/output/5/link", 1);
            verify(view.rowHeader(2).linked && view.rowHeader(3).linked && !view.rowHeader(28).linked);
            verify(view.columnHeader(4).linked && !view.columnHeader(6).linked);
        }

        // --- Readout

        function test_readout() {
            Mixer.rename(0, 0, "Vox");
            Mixer.rename(1, 1, "Drums");
            Mixer.rename(2, 4, "Phones 1 L");
            setLevel(0, 4, Math.pow(10, -6 / 20));
            compare(view.readout, "");
            move(0, 4);
            tryCompare(view, "readout", "Vox to Phones 1 L, -6.0 dB");
            setLevel(0, 4, 0);
            compare(view.readout, "Vox to Phones 1 L, off");
            view.scrollY = 200;
            move(27, 4);
            tryCompare(view, "readout", "Playback Drums to Phones 1 L, off");
            setLevel(0, 4, 1);
            // The keyboard's cell, as soon as that is used
            takeFocus();
            for (let i = 0; i < 4; ++i)
                keyClick(Qt.Key_Right);
            compare(view.readout, "Vox to Phones 1 L, 0.0 dB");
            compare(cells.Accessible.name, "Vox to Phones 1 L");
            compare(cells.Accessible.description, "0.0 dB");
            Mixer.set("/input/1/mute", 1);
            compare(view.readout, "Vox to Phones 1 L, 0.0 dB, muted");
            Mixer.set("/input/1/mute", 0);
            Mixer.set("/input/2/solo", 1);
            compare(view.readout, "Vox to Phones 1 L, 0.0 dB, silent while others are soloed");
            // The pointer has its say again only when it moves
            view.scrollY = 26;
            wait(50);
            compare(view.readout.slice(0, 5), "Vox t");
            move(4, 6);
            tryVerify(() => view.readout.startsWith(Mixer.inputs.data(Mixer.inputs.index(4, 0), StripModel.NameRole)));
        }

        // --- Click

        function test_clickToggles() {
            click(3, 5);
            compare(level(3, 5), 1);
            tryVerify(() => Rig.value("/input/4/send/3/level") === 1);
            click(3, 5);
            compare(level(3, 5), 0);
            // Back to 0 dB, not to where it was
            setLevel(3, 5, 0.1);
            click(3, 5);
            compare(level(3, 5), 0);
            click(3, 5);
            compare(level(3, 5), 1);
        }

        function test_onlyTheCellThatIsClicked() {
            view.width = 700;
            view.scrollX = 33;
            view.scrollY = 411;
            const expected = mix();
            for (const [dx, dy] of [[-18, -12], [18, 12], [0, 0]]) {
                press(30, 7, dx, dy);
                compare(mix(), expected); // the press alone does nothing
                release(30, 7, dx, dy);
                expected[30 * 26 + 7] = expected[30 * 26 + 7] > 0 ? 0 : 1;
                compare(mix(), expected);
            }
        }

        function test_releasedElsewhere_data() {
            return [
                { tag: "next column", row: 5, column: 6 },
                { tag: "far away", row: 9, column: 2 }
            ];
        }
        function test_releasedElsewhere(data) {
            setLevel(5, 5, 0);
            const before = mix();
            press(5, 5);
            const p = at(data.row, data.column);
            mouseRelease(cells, p.x, p.y);
            compare(mix(), before);
        }

        // Sideways and back again is no click, nor a drag.
        function test_strayedAside() {
            const before = mix();
            press(5, 5);
            move(5, 7);
            move(5, 5);
            release(5, 5);
            compare(mix(), before);
        }

        function test_gapsAndRightButton() {
            const before = mix();
            const p = at(5, 5);
            mouseClick(cells, p.x + matrix.cellSize.width / 2 + 2, p.y);
            mouseClick(cells, p.x, p.y, Qt.RightButton);
            compare(mix(), before);
        }

        // Somebody else switched it meanwhile: then the click aimed at something else.
        function test_changedMeanwhile() {
            press(5, 5);
            setLevel(5, 5, 0.5);
            release(5, 5);
            compare(level(5, 5), 0.5);
            press(5, 5);
            setLevel(5, 5, 0);
            release(5, 5);
            compare(level(5, 5), 0);
        }

        // --- Drag

        function test_drag() {
            setLevel(5, 5, 0.5);
            const before = mix();
            press(5, 5);
            move(5, 5, 0, -3); // a shaking hand
            compare(level(5, 5), 0.5);
            move(5, 5, 0, -5);
            verify(cells.dragging);
            verify(level(5, 5) > 0.5 && level(5, 5) < 0.52); // without a jump
            move(5, 5, 0, -45);
            const up = level(5, 5);
            verify(up > 0.7 && up < 1.2);
            move(5, 5, 0, 20);
            verify(level(5, 5) < 0.5 && level(5, 5) > 0);
            release(5, 5, 0, 20); // on another cell
            verify(!cells.dragging);
            const now = mix(), changed = level(5, 5);
            before[5 * 26 + 5] = changed;
            compare(now, before);
            tryVerify(() => Math.abs(Rig.value("/input/6/send/3/level") - changed) < 1e-9);
        }

        function test_dragFine() {
            setLevel(5, 5, 0.5);
            press(5, 5);
            move(5, 5, 0, -4);
            const p = at(5, 5, 0, -44);
            mouseMove(cells, p.x, p.y, -1, Qt.LeftButton, Qt.ShiftModifier);
            verify(level(5, 5) > 0.5 && level(5, 5) < 0.56);
            release(5, 5, 0, -44);
        }

        function test_dragFromOffAndBack() {
            press(5, 5);
            move(5, 5, 0, 30); // below off
            compare(level(5, 5), 0);
            move(5, 5, 0, 5);
            compare(level(5, 5), 0); // it waits for the pointer
            move(5, 5, 0, -30);
            verify(level(5, 5) > 0 && level(5, 5) < 0.1);
            move(5, 5, 0, 30);
            compare(level(5, 5), 0);
            release(5, 5, 0, 30);
            compare(level(5, 5), 0);
        }

        // The cells move under the pointer; the drag goes on as the hand does.
        function test_dragWhileTheMatrixMoves() {
            setLevel(8, 5, 0.5);
            const before = mix();
            press(8, 5);
            move(8, 5, 0, -5);
            const here = at(8, 5, 0, -5), now = level(8, 5);
            view.scrollY = 90;
            mouseMove(cells, here.x, here.y + 1);
            near(level(8, 5), now, 0.01);
            mouseRelease(cells, here.x, here.y + 1);
            before[8 * 26 + 5] = level(8, 5);
            compare(mix(), before);
        }

        function test_scrolledUnderAPress() {
            const before = mix();
            press(8, 5);
            const here = at(8, 5);
            view.scrollY = 78;
            mouseRelease(cells, here.x, here.y);
            compare(mix(), before);
        }

        // Others' changes wait until the drag ends.
        function test_dragHoldsTheCell() {
            setLevel(5, 5, 0.5);
            press(5, 5);
            move(5, 5, 0, -10);
            const now = level(5, 5);
            wait(50); // so that the service has ours already
            Rig.set("/input/6/send/3/level", 0.1);
            wait(50);
            compare(level(5, 5), now);
            release(5, 5, 0, -10);
        }

        function test_escapeTakesADragBack() {
            setLevel(5, 5, 0.25);
            const before = mix();
            press(5, 5);
            move(5, 5, 0, -40);
            keyClick(Qt.Key_Escape);
            compare(mix(), before);
            move(5, 5, 0, -60);
            release(5, 5);
            compare(mix(), before);
            // A press alone, too
            press(5, 5);
            keyClick(Qt.Key_Escape);
            release(5, 5);
            compare(mix(), before);
        }

        // Both strips of a linked pair, pans included, here and in the service
        function test_escapeRestoresTheSend_data() {
            return [
                { tag: "linked, both to the left", link: 1, level: 1, pan: 0.2, partnerPan: 0.2 },
                { tag: "linked, mirrored", link: 1, level: 1, pan: 0.2, partnerPan: 0.8 },
                { tag: "linked, off", link: 1, level: 0, pan: 0.5, partnerPan: 0.3 },
                { tag: "off", link: 0, level: 0, pan: 0.5, partnerPan: 0.5 },
                { tag: "odd numbers", link: 0, level: 0.123456789, pan: 0.3, partnerPan: 0.7 }
            ];
        }
        function test_escapeRestoresTheSend(data) {
            const values = {
                "/input/5/send/1/pan": data.pan, "/input/5/send/1/level": data.level,
                "/input/6/send/1/pan": data.partnerPan, "/input/6/send/1/level": data.link ? data.level : 0.7
            };
            for (const path in values)
                Rig.set(path, values[path]);
            Rig.set("/input/5/link", data.link);
            tryVerify(() => Rig.shown("/input/5/link") === data.link
                            && Object.keys(values).every(path => Rig.shown(path) === values[path]));
            const all = mix();
            for (const wait_ of [0, 50]) { // before and after the service has the drag
                press(4, 0);
                move(4, 0, 0, -10);
                wait(wait_);
                move(4, 0, 0, -20);
                verify(level(4, 0) !== all[4 * 26]);
                wait(wait_);
                keyClick(Qt.Key_Escape);
                for (const path in values)
                    compare(Rig.shown(path), values[path], path);
                release(4, 0, 0, -20);
                wait(80);
                for (const path in values) {
                    compare(Rig.shown(path), values[path], path);
                    compare(Rig.value(path), values[path], path);
                }
                compare(mix(), all);
                wait(Application.styleHints.mouseDoubleClickInterval);
            }
        }

        // Escape has nothing to take back then, least of all from somebody else.
        function test_escapeBeforeAnyChange() {
            setLevel(5, 5, 2);
            press(5, 5);
            move(5, 5, 0, -10); // it is at the top already
            verify(cells.dragging);
            wait(50);
            Rig.set("/input/6/send/3/level", 0.25);
            wait(50);
            keyClick(Qt.Key_Escape);
            release(5, 5, 0, -10);
            wait(50);
            compare(Rig.value("/input/6/send/3/level"), 0.25);
            compare(level(5, 5), 0.25);
        }

        function test_otherKeysWaitForTheMouse() {
            setLevel(5, 5, 0.25);
            press(5, 5);
            move(5, 5, 0, -10);
            const before = mix();
            for (const key of [Qt.Key_Delete, Qt.Key_Return, Qt.Key_PageUp, Qt.Key_Right, Qt.Key_3])
                keyClick(key);
            verify(!cells.editing);
            compare([cells.focusRow, cells.focusColumn], [5, 5]);
            compare(mix(), before);
            release(5, 5, 0, -10);
            compare(mix(), before);
        }

        // --- What ends a gesture

        function test_endings_data() {
            const ends = {
                "other layout": () => { Rig.setDoubleSpeed(true); tryCompare(matrix, "rows", 28); },
                "service gone": goOn => {
                    Rig.stop();
                    tryCompare(Mixer, "connected", false);
                    Rig.start();
                    for (let i = 0; i < 50 && !Mixer.connected; ++i) {
                        goOn();
                        wait(100);
                    }
                    verify(Mixer.connected);
                },
                "hidden": () => { view.visible = false; view.visible = true; },
                "disabled": () => { view.enabled = false; view.enabled = true; },
                "linked": () => Mixer.set("/input/6/link", 1),
                "smaller": () => { view.width = 1100; view.scrollY = 30; }
            };
            const rows = [];
            for (const what in ends) {
                rows.push({ tag: "click, " + what, drag: false, end: ends[what] });
                if (what !== "smaller")
                    rows.push({ tag: "drag, " + what, drag: true, end: ends[what] });
            }
            return rows;
        }
        function test_endings(data) {
            const here = at(5, 5);
            mousePress(cells, here.x, here.y);
            if (data.drag) {
                mouseMove(cells, here.x, here.y - 60);
                verify(level(5, 5) > 0);
            }
            data.end(() => {});
            verify(!cells.dragging);
            wait(50);
            const before = mix();
            if (data.drag)
                mouseMove(cells, here.x, here.y - 90);
            mouseRelease(cells, here.x, here.y);
            compare(mix(), before);
        }

        // The wheel still turns, and whatever is under the pointer now is not what
        // it was turned for.
        function test_endingsOfAWheelRun_data() {
            return test_endings_data().filter(row => row.drag);
        }
        function test_endingsOfAWheelRun(data) {
            setLevel(5, 12, 0.5);
            const here = at(5, 12);
            mouseMove(cells, here.x, here.y);
            const notch = () => mouseWheel(cells, here.x, here.y, 0, -120);
            notch();
            verify(level(5, 12) < 0.5);
            data.end(notch);
            for (let row = 0; row < 14; ++row)
                for (let column = 0; column < matrix.columns; ++column)
                    setLevel(row, column, 0.5);
            wait(50);
            const before = mix();
            for (let i = 0; i < 6; ++i) {
                notch();
                wait(100);
            }
            compare(mix(), before);
        }

        // --- Wheel

        function test_wheel() {
            setLevel(5, 5, 0.5);
            const before = db(0.5);
            wheel(5, 5, 120);
            near(db(level(5, 5)), before + 0.5);
            wheel(5, 5, -240);
            near(db(level(5, 5)), before - 0.5);
            wheel(5, 5, 120, Qt.ShiftModifier);
            near(db(level(5, 5)), before - 0.4);
            compare(view.scrollY, 0);
        }

        function test_wheelOnAnEmptyCellScrolls() {
            const before = mix();
            wheel(5, 5, -120);
            verify(view.scrollY > 0);
            compare(mix(), before);
        }

        function test_scrollingTurnsNothing_data() {
            return [
                { tag: "from an empty cell", start: () => wheel(3, 5, -120) },
                { tag: "from a column header", start: () => mouseWheel(view.columnHeader(3), 5, 5, 0, -120) },
                { tag: "from a row header", start: () => mouseWheel(view.rowHeader(3), 5, 5, 0, -120) }
            ];
        }
        function test_scrollingTurnsNothing(data) {
            for (let row = 0; row < 52; ++row)
                setLevel(row, 8, 0.5);
            const before = mix(), p = at(4, 8);
            data.start();
            const y = view.scrollY;
            verify(y > 0);
            for (let i = 0; i < 4; ++i) {
                mouseWheel(cells, p.x, p.y, 0, -120);
                wait(60);
            }
            verify(view.scrollY > y);
            wait(500); // the finger goes back to the top of the wheel
            mouseWheel(cells, p.x, p.y, 0, -120);
            compare(mix(), before);
            wait(500);
            // Once the pointer goes somewhere, it is about what is there
            mouseMove(cells, p.x, p.y + 8);
            mouseWheel(cells, p.x, p.y + 8, 0, 120);
            verify(JSON.stringify(mix()) !== JSON.stringify(before));
        }

        // Turning a cell off with the wheel does not go on to scroll, nor to
        // another cell.
        function test_wheelStaysWithItsCell() {
            setLevel(5, 5, 0.0011);
            setLevel(5, 6, 0.5);
            for (let i = 0; i < 5; ++i)
                wheel(5, 5, -120);
            compare(level(5, 5), 0);
            compare(view.scrollY, 0);
            wheel(5, 6, -120);
            compare(level(5, 6), 0.5);
            compare(view.scrollY, 0);
            wait(400);
            wheel(5, 6, -120);
            verify(level(5, 6) < 0.5);
        }

        function test_wheelDuringADrag() {
            setLevel(5, 5, 0.5);
            press(5, 5);
            move(5, 5, 0, -10);
            const before = mix();
            wheel(5, 5, 120);
            wheel(9, 9, -120);
            compare(mix(), before);
            compare(view.scrollY, 0);
            release(5, 5, 0, -10);
        }

        // --- Typing

        function test_typing() {
            click(5, 5);
            const before = mix();
            type("-6");
            verify(cells.editing);
            compare(mix(), before);
            keyClick(Qt.Key_Return);
            verify(!cells.editing && cells.activeFocus);
            near(db(level(5, 5)), -6);
            compare([cells.focusRow, cells.focusColumn], [5, 5]);
            type("3");
            keyClick(Qt.Key_Enter);
            near(db(level(5, 5)), 3);
            type("-12,5");
            keyClick(Qt.Key_Tab);
            near(db(level(5, 5)), -12.5);
            verify(cells.activeFocus);
            compare([cells.focusRow, cells.focusColumn], [5, 6]);
            compare(level(5, 6), 0);
        }

        function test_typingIsGivenUp() {
            click(5, 5);
            type("-6");
            keyClick(Qt.Key_Escape);
            verify(!cells.editing && cells.activeFocus);
            compare(level(5, 5), 1);
            type("-");
            keyClick(Qt.Key_Return); // makes no sense
            compare(level(5, 5), 1);
        }

        // The same text as at the start is news if the level is another by now.
        function test_typedWhatItWas_data() {
            return [
                { tag: "by typing", begin: () => type("0.0") },
                { tag: "with F2", begin: () => { keyClick(Qt.Key_F2); type("0.0"); } },
                { tag: "left by a click", begin: () => type("0.0"), leave: () => mouseClick(elsewhere) },
                { tag: "left by Tab", begin: () => type("0.0"), leave: () => keyClick(Qt.Key_Tab) }
            ];
        }
        function test_typedWhatItWas(data) {
            click(5, 5);
            data.begin();
            wait(50);
            Rig.set("/input/6/send/3/level", 0.5);
            tryVerify(() => level(5, 5) === 0.5);
            const leave = data.leave ?? (() => keyClick(Qt.Key_Return));
            leave();
            compare(level(5, 5), 1);
            tryVerify(() => Rig.value("/input/6/send/3/level") === 1);
            if (data.leave)
                click(5, 5); // back to it, which turns it off
            Mixer.setCell(0, 5, 5, 1);
            // With nothing typed, there is nothing to set
            keyClick(Qt.Key_F2);
            Rig.set("/input/6/send/3/level", 0.5);
            tryVerify(() => level(5, 5) === 0.5);
            leave();
            verify(!cells.editing);
            wait(50);
            compare(Rig.value("/input/6/send/3/level"), 0.5);
        }

        function test_typedAndClickedElsewhere_data() {
            return [
                { tag: "a cell", act: () => click(9, 9) },
                { tag: "the same row", act: () => click(5, 7) },
                { tag: "a header", act: () => mouseClick(view.columnHeader(8)) },
                { tag: "outside", act: () => mouseClick(elsewhere) }
            ];
        }
        // The click commits, and does nothing else to the mix.
        function test_typedAndClickedElsewhere(data) {
            click(5, 5);
            const expected = mix();
            type("-6");
            data.act();
            verify(!cells.editing);
            expected[5 * 26 + 5] = level(5, 5);
            near(db(level(5, 5)), -6);
            compare(mix(), expected);
        }

        // The second half of a double-click has as little to say, but another cell
        // can be clicked at once.
        function test_typedAndDoubleClickedElsewhere() {
            click(5, 5);
            type("-6");
            click(9, 9);
            click(9, 9);
            compare(level(9, 9), 0);
            click(12, 9);
            compare(level(12, 9), 1);
            wait(Application.styleHints.mouseDoubleClickInterval + 50);
            click(9, 9);
            compare(level(9, 9), 1);
        }

        function test_typedLevelIsGivenUp_data() {
            return [
                { tag: "scrolled", act: () => view.scrollY = 400 },
                { tag: "wheel", act: () => { for (let i = 0; i < 5; ++i) wheel(12, 12, -120); } },
                { tag: "hidden", act: () => view.visible = false },
                { tag: "disabled", act: () => view.enabled = false },
                { tag: "other layout", act: () => { Rig.setDoubleSpeed(true); tryCompare(matrix, "rows", 28); } }
            ];
        }
        function test_typedLevelIsGivenUp(data) {
            click(5, 5);
            type("-6");
            data.act();
            tryVerify(() => !cells.editing);
            wait(30);
            view.visible = view.enabled = true;
            if (data.tag !== "other layout")
                compare(level(5, 5), 1);
            else
                verify(!mix().includes(Math.pow(10, -6 / 20)));
        }

        function test_wheelWhileTyping() {
            setLevel(5, 8, 0.5);
            click(5, 5);
            const before = mix();
            type("-6");
            wheel(5, 8, 120);
            wheel(5, 5, 120);
            compare(mix(), before);
            keyClick(Qt.Key_Escape);
        }

        // --- The limit of a pair: left and right together have +6 dB

        function test_limit_data() {
            return [
                { tag: "click", act: () => click(5, 5) },
                { tag: "typed", act: () => { cells.focusRow = cells.focusColumn = 5; takeFocus(); type("0"); keyClick(Qt.Key_Return); } },
                { tag: "key", act: () => { cells.focusRow = cells.focusColumn = 5; takeFocus(); keyClick(Qt.Key_Return); } },
                { tag: "drag", act: () => { press(5, 5); move(5, 5, 0, -150); move(5, 5, 0, -180); } }
            ];
        }
        function test_limit(data) {
            setLevel(5, 4, 1.5);
            compare(cells.limitText, "");
            data.act();
            near(level(5, 5), 0.5);
            near(level(5, 4), 1.5);
            compare(cells.limitText, "Limited to -6.0 dB: left and right share +6 dB");
            verify(Tips.visible);
            compare(Tips.text, cells.limitText);
            release(5, 5, 0, -180);
            tryCompare(cells, "limitText", "", 5000);
            verify(!Tips.visible || !Tips.text.startsWith("Limited"));
        }

        function test_noRoomAtAll() {
            setLevel(5, 4, 2);
            click(5, 5);
            compare(level(5, 5), 0);
            compare(cells.limitText, "No room: left and right share +6 dB");
            // It goes with the next thing that is done
            click(8, 8);
            compare(cells.limitText, "");
        }

        function test_noHintWithoutALimit() {
            click(5, 5);
            press(5, 5);
            move(5, 5, 0, -200); // +6 dB, as much as there is
            compare(level(5, 5), 2);
            compare(cells.limitText, "");
            release(5, 5, 0, -200);
        }

        // --- Linked strips do as the client says

        function test_linked() {
            Mixer.set("/input/5/link", 1);
            click(4, 4);
            compare([level(4, 4), level(4, 5), level(5, 4), level(5, 5)], [1, 0, 0, 1]);
            press(4, 4);
            move(4, 4, 0, 30);
            verify(level(4, 4) < 1);
            compare(level(5, 5), level(4, 4));
            keyClick(Qt.Key_Escape);
            compare([level(4, 4), level(4, 5), level(5, 4), level(5, 5)], [1, 0, 0, 1]);
            release(4, 4);
        }

        // --- Keyboard

        function test_arrows() {
            takeFocus();
            const before = mix();
            for (const key of [Qt.Key_Left, Qt.Key_Up])
                keyClick(key);
            compare([cells.focusRow, cells.focusColumn], [0, 0]);
            for (const key of [Qt.Key_Down, Qt.Key_Down, Qt.Key_Right])
                keyClick(key);
            compare([cells.focusRow, cells.focusColumn], [2, 1]);
            view.width = 700;
            for (let i = 0; i < 60; ++i) {
                keyClick(Qt.Key_Down);
                verify(shownInView(cells.focusRow, cells.focusColumn));
            }
            for (let i = 0; i < 30; ++i) {
                keyClick(Qt.Key_Right);
                verify(shownInView(cells.focusRow, cells.focusColumn));
            }
            compare([cells.focusRow, cells.focusColumn], [51, 25]);
            for (let i = 0; i < 60; ++i)
                keyClick(Qt.Key_Up);
            compare(view.scrollY, 0);
            compare(mix(), before);
        }

        function test_keys() {
            cells.focusRow = cells.focusColumn = 5;
            takeFocus();
            keyClick(Qt.Key_Return);
            compare(level(5, 5), 1);
            keyClick(Qt.Key_PageDown);
            near(db(level(5, 5)), -3);
            keyClick(Qt.Key_PageUp);
            keyClick(Qt.Key_PageUp);
            near(db(level(5, 5)), 3);
            keyClick(Qt.Key_Return);
            compare(level(5, 5), 0);
            keyClick(Qt.Key_Return);
            compare(level(5, 5), 1); // not +3
            keyClick(Qt.Key_Delete);
            compare(level(5, 5), 0);
            keyClick(Qt.Key_Delete);
            compare(level(5, 5), 0);
            keyClick(Qt.Key_PageDown);
            compare(level(5, 5), 0);
            const before = mix();
            keyClick(Qt.Key_3, Qt.ControlModifier);
            keyClick(Qt.Key_Return, Qt.AltModifier);
            keyClick(Qt.Key_Escape);
            verify(!cells.editing);
            compare(mix(), before);
        }

        function test_keysOutOfView_data() {
            return [
                { tag: "Return", key: Qt.Key_Return },
                { tag: "Delete", key: Qt.Key_Delete },
                { tag: "PageUp", key: Qt.Key_PageUp },
                { tag: "PageDown", key: Qt.Key_PageDown },
                { tag: "digit", key: Qt.Key_4 },
                { tag: "just out of view", key: Qt.Key_Delete, scrollY: 15 }
            ];
        }
        // The first key only brings the cell back.
        function test_keysOutOfView(data) {
            setLevel(0, 0, 0.5);
            const before = mix();
            takeFocus();
            view.scrollY = data.scrollY ?? 300;
            keyClick(data.key);
            compare(mix(), before);
            verify(!cells.editing);
            verify(shownInView(0, 0));
            compare(view.scrollY, 0);
            // Nor does it do more while it is held down
            for (let i = 0; i < 3; ++i)
                Rig.repeatKey(data.key, data.key === Qt.Key_4 ? "4" : "");
            compare(mix(), before);
            verify(!cells.editing);
            keyClick(data.key);
            verify(cells.editing || level(0, 0) !== 0.5);
            keyClick(Qt.Key_Escape);
        }
        function test_heldKeys() {
            setLevel(5, 5, 0.5);
            cells.focusRow = cells.focusColumn = 5;
            takeFocus();
            keyClick(Qt.Key_PageDown);
            Rig.repeatKey(Qt.Key_PageDown, "");
            near(db(level(5, 5)), db(0.5) - 6);
            keyClick(Qt.Key_Down);
            Rig.repeatKey(Qt.Key_Down, "");
            compare(cells.focusRow, 7);
        }

        function test_accessibleSteps() {
            setLevel(0, 0, 0.5);
            takeFocus();
            cells.Accessible.increaseAction();
            near(db(level(0, 0)), db(0.5) + 0.5);
            cells.Accessible.decreaseAction();
            near(db(level(0, 0)), db(0.5));
            view.scrollY = 300;
            cells.Accessible.increaseAction();
            near(db(level(0, 0)), db(0.5));
        }

        // Another layout has fewer cells.
        function test_focusStaysInside() {
            cells.focusRow = 51;
            cells.focusColumn = 25;
            Rig.setDoubleSpeed(true);
            tryCompare(matrix, "rows", 28);
            compare([cells.focusRow, cells.focusColumn], [27, 13]);
            verify(view.scrollY <= view.maxScrollY);
        }
        // An input stays an input, and a playback the same playback.
        function test_focusStaysWithItsKind_data() {
            return [
                { tag: "input 15", from: 14, to: 13, back: 13 },
                { tag: "input 3", from: 2, to: 2, back: 2 },
                { tag: "playback 1", from: 26, to: 14, back: 26 },
                { tag: "playback 20", from: 45, to: 27, back: 39 }
            ];
        }
        function test_focusStaysWithItsKind(data) {
            cells.focusRow = data.from;
            Rig.setDoubleSpeed(true);
            tryCompare(matrix, "rows", 28);
            compare(cells.focusRow, data.to);
            Rig.setDoubleSpeed(false);
            tryCompare(matrix, "rows", 52);
            compare(cells.focusRow, data.back);
        }
    }
}
