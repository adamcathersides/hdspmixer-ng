// SPDX-License-Identifier: GPL-2.0-or-later
// The wheel, typing, and what ends a gesture.
import QtQuick
import QtTest
import Hdspmixer
import Rig

MatrixScene {
    id: scene

    MatrixCase {
        view: scene.view
        elsewhere: scene.elsewhere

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
    }
}
