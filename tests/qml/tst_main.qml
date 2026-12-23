// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    Component {
        id: mainComponent
        Main { canDraw: true }
    }
    Component {
        id: softwareComponent
        Main { canDraw: false }
    }

    Component {
        id: otherWindow
        Window {
            width: 100
            height: 100
            visible: true
        }
    }

    TestCase {
        name: "Main"
        when: windowShown

        property Main main: null

        function init() {
            failOnWarning(/.?/);
            main = createTemporaryObject(mainComponent, null);
            tryCompare(main, "visible", true);
            main.requestActivate();
        }
        function cleanup() {
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }
        function start() {
            Rig.start();
            tryCompare(main, "ready", true);
            mixer().forceActiveFocus();
        }
        function mixer() { return findChild(main.contentItem, "mixer"); }
        function child(name) { return findChild(main.contentItem, name); }

        function test_message() {
            const message = child("message");
            verify(message.visible && !mixer().visible);
            compare(message.title, "Waiting for the mixer service");
            Rig.startWithout("No RME card found.");
            tryCompare(message, "title", "No sound card");
            compare(message.reason, "No RME card found.");
            start();
            verify(!message.visible && mixer().visible);
            Rig.setPresent(false);
            tryCompare(message, "visible", true);
            Rig.setPresent(true);
            tryCompare(message, "visible", false);
            Rig.stop();
            tryCompare(message, "visible", true);
        }

        // --- Starting the service

        function test_startingTheService() {
            const message = child("message"), action = findChild(child("message"), "action");
            Rig.putProgram("exec sleep 1");
            Launcher.start();
            compare(message.title, "Starting the mixer service");
            verify(!action.visible);
            compare(child("status").text, "Starting");
            tryCompare(message, "title", "The mixer service could not be started");
            verify(message.reason.includes("It does not answer."));
            verify(action.visible);
            start();
            compare(Launcher.problem, "");
        }

        function test_theServiceCannotStart() {
            const message = child("message"), action = findChild(child("message"), "action");
            Rig.putProgram("echo 'hdspmixerd: The disk is full.' >&2; exit 1");
            Launcher.start();
            tryCompare(message, "title", "The mixer service could not be started");
            verify(message.reason.includes("\u201cThe disk is full.\u201d"));
            verify(message.reason.includes("service.log"));
            compare(action.text, "Try again");
            Rig.putProgram("");
            waitForRendering(main.contentItem);
            mouseClick(action);
            compare(message.title, "Starting the mixer service");
            tryVerify(() => message.reason.includes("was not found"));
            // With the keyboard, too
            action.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            verify(Launcher.starting);
            start();
        }

        function test_theServiceStops() {
            start();
            Rig.stop();
            const message = child("message");
            tryCompare(message, "visible", true);
            compare(message.title, "The mixer service has stopped");
            compare(findChild(child("message"), "action").text, "Start it again");
            verify(!Launcher.starting); // not unless the user wants it
            compare(child("status").text, "Not connected");
        }

        function test_anOlderService() {
            ignoreWarning(/The mixer service says: Old/);
            Rig.startOldService();
            const message = child("message");
            tryCompare(message, "title", "The mixer service cannot be used");
            verify(message.reason.includes("An older mixer service is running"));
            compare(child("hint").text, Mixer.lastError);
            verify(child("hint").color === Theme.error);
            start();
            compare(child("hint").text.slice(0, 5), "Click");
        }

        // --- The status bar

        function test_status() {
            start();
            compare(child("status").text, Mixer.cardName + ", 32\u201348 kHz");
            Rig.setDoubleSpeed(true);
            tryCompare(child("status"), "text", Mixer.cardName + ", 64\u201396 kHz");
            Rig.setPresent(false);
            tryCompare(child("status"), "text", "No card");
        }

        function test_warning() {
            const hint = child("hint");
            Rig.setOtherMixer(true);
            start();
            Rig.setOtherMixer(false);
            compare(hint.text, "The old hdspmixer is also running. Close it so the two don't overwrite each other.");
            verify(hint.color === Theme.warning);
            verify(hint.visible && !hint.truncated);
            // It goes away by itself.
            tryVerify(() => hint.text.startsWith("Click"), 5000);
            verify(hint.color === Theme.dim);
        }

        function test_theOldMixerChangedLevels() {
            Rig.setOtherMixer(true);
            start();
            Rig.poke(0, 0, 9999);
            Rig.setOtherMixer(false);
            const hint = child("hint");
            tryCompare(hint, "text", "The old hdspmixer has changed levels on the card. Press \"Read from card\" to show them.", 5000);
            verify(!hint.truncated);
            compare(Mixer.cell(0, 0, 0), 0);
            mouseClick(child("readCard"));
            mouseClick(child("readYes"));
            tryVerify(() => hint.text.startsWith("Click"));
            verify(Mixer.cell(0, 0, 0) > 0.3);
        }

        function test_longWarningsHaveATip() {
            Rig.setOtherMixer(true);
            start();
            Rig.setOtherMixer(false);
            main.width = 640;
            const hint = child("hint");
            waitForRendering(main.contentItem);
            verify(!hint.truncated && hint.lineCount === 2);
            mouseMove(hint, 20, 10);
            tryCompare(Tips, "visible", true, 2000);
            compare(Tips.text, hint.text);
        }

        function test_readFromCard() {
            start();
            Mixer.set("/playback/1/mute", 1);
            Mixer.set("/input/3/send/1/level", 0.5);
            tryVerify(() => Rig.value("/input/3/send/1/level") === 0.5);
            wait(50);
            const read = child("readCard"), question = child("question"), writes = Rig.cardWrites();
            const cell = Mixer.cell(0, 2, 0);
            verify(cell > 0);
            verify(!question.visible);
            mouseClick(read);
            verify(question.visible && !read.visible && !child("hint").visible);
            wait(50);
            compare(Mixer.cell(1, 0, 0), 1); // so far it is only a question
            mouseClick(child("readNo"));
            verify(!question.visible && read.visible);
            wait(50);
            compare(Mixer.cell(1, 0, 0), 1);

            mouseClick(read);
            mouseClick(child("readYes"));
            verify(!question.visible);
            tryVerify(() => Mixer.cell(1, 0, 0) === 0); // it was muted, so the card has it off
            compare(Mixer.muteCount, 0);
            verify(Math.abs(Mixer.cell(0, 2, 0) - cell) < 1e-3);
            wait(1100);
            compare(Rig.cardWrites(), writes);
        }

        function test_doubleClickReadsNothing() {
            start();
            Mixer.set("/playback/1/mute", 1);
            const read = child("readCard");
            waitForRendering(main.contentItem);
            const at = read.mapToItem(main.contentItem, read.width / 2, read.height / 2);
            for (const x of [at.x, at.x - read.width / 2 + 2, at.x + read.width / 2 - 2]) {
                mouseClick(main.contentItem, x, at.y);
                waitForRendering(main.contentItem);
                mouseClick(main.contentItem, x, at.y);
                wait(50);
                compare(Mixer.muteCount, 1);
                keyClick(Qt.Key_Escape);
                verify(!child("question").visible);
            }
        }

        function test_readFromCardByKeyboard() {
            start();
            Mixer.set("/playback/1/mute", 1);
            const read = child("readCard");
            read.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            verify(child("readNo").activeFocus); // Enter twice does nothing
            keyClick(Qt.Key_Escape);
            verify(!child("question").visible && read.activeFocus);
            keyClick(Qt.Key_Return);
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            verify(child("readYes").activeFocus);
            keyClick(Qt.Key_Return);
            tryCompare(Mixer, "muteCount", 0);
        }

        // The answer must not be about something else than the question.
        function test_theQuestionEndsWithTheConnection() {
            start();
            mouseClick(child("readCard"));
            Rig.stop();
            tryCompare(main, "ready", false);
            verify(!child("question").visible && !child("readCard").visible);
            start();
            verify(!child("question").visible);
            mouseClick(child("readCard"));
            Rig.setDoubleSpeed(true);
            tryCompare(Mixer.outputs, "count", 14);
            verify(!child("question").visible);
        }

        // --- What the window remembers

        function test_memory() {
            const memory = Rig.newMemory();
            let window = createTemporaryObject(mainComponent, null, { memory: memory });
            Rig.start();
            tryCompare(window, "ready", true);
            window.width = 700;
            window.height = 500;
            window.requestActivate();
            tryCompare(window, "active", true);
            findChild(window.contentItem, "mixer").toggleRow(1);
            Mixer.selectedPair = 4;
            window.showMatrix(true);
            tryCompare(memory, "size", Qt.size(700, 500));
            window.close();
            window.destroy();
            wait(0);

            Rig.stop();
            tryCompare(Mixer, "connected", false);
            Mixer.selectedPair = 0;
            window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
            compare([window.width, window.height], [700, 500]);
            verify(window.matrixShown);
            compare(findChild(window.contentItem, "mixer").rows.map(row => row.expanded), [true, false, true]);
            Rig.start();
            tryCompare(window, "ready", true);
            compare(Mixer.selectedPair, 4);
            window.showMatrix(false);
            findChild(window.contentItem, "mixer").toggleRow(1);
            Mixer.selectedPair = 0;
        }

        // At 96 kHz there are only 7 mixes. That is no reason to forget the user's.
        function test_memoryKeepsTheChosenMix() {
            const memory = Rig.newMemory();
            let window = createTemporaryObject(mainComponent, null, { memory: memory });
            Rig.start();
            tryCompare(window, "ready", true);
            Mixer.selectedPair = 12;
            Rig.setDoubleSpeed(true);
            tryCompare(Mixer, "selectedPair", 6);
            compare(memory.mix, 12);
            window.close();
            window.destroy();
            wait(0);
            window = createTemporaryObject(mainComponent, null, { memory: Rig.newMemory() });
            tryCompare(window, "wasReady", true);
            compare(Mixer.selectedPair, 6);
            Rig.setDoubleSpeed(false);
            tryCompare(Mixer, "selectedPair", 12);
            Mixer.selectedPair = 0;
        }

        // Its size before that is what counts when it is made smaller again.
        function test_maximized() {
            const memory = Rig.newMemory();
            memory.size = Qt.size(650, 450);
            memory.maximized = true;
            const window = createTemporaryObject(mainComponent, null, { memory: memory });
            tryCompare(window, "visibility", Window.Maximized);
            wait(50);
            compare(memory.size, Qt.size(650, 450));
            window.showNormal();
            tryCompare(memory, "maximized", false);
            window.showMaximized();
            tryCompare(memory, "maximized", true);
            verify(memory.size.width < window.screen.width || window.screen.width <= 650);
            window.close();
            wait(0);
            memory.maximized = false;
        }

        function test_anotherScreen_data() {
            return [{ size: Qt.size(9000, 9000) }, { size: Qt.size(20, 20) }, { size: Qt.size(9000, 450) }];
        }
        function test_anotherScreen(data) {
            const memory = Rig.newMemory();
            memory.size = data.size;
            const window = createTemporaryObject(mainComponent, null, { memory: memory });
            verify(window.width >= 640 && window.height >= 400);
            verify(window.width <= window.screen.width && window.height <= window.screen.height);
            memory.size = Qt.size(0, 0);
        }

        // --- Without a graphics card

        function test_softwareRenderer() {
            const window = createTemporaryObject(softwareComponent, null);
            Rig.start();
            tryCompare(window, "ready", true);
            window.requestActivate();
            tryCompare(window, "active", true);
            verify(findChild(window.contentItem, "hint").text.startsWith("No meters"));
            window.showMatrix(true);
            const view = findChild(window.contentItem, "matrix"), before = Rig.cardWrites();
            verify(findChild(view, "cannotDraw").visible);
            waitForRendering(window.contentItem);
            for (const [x, y] of [[300, 200], [400, 300], [200, 350]]) {
                mouseClick(window.contentItem, x, y);
                mouseWheel(window.contentItem, x, y, 0, 120);
            }
            for (const key of ["1", Qt.Key_Return, Qt.Key_Down, Qt.Key_PageUp, Qt.Key_Space])
                keyClick(key);
            wait(50);
            compare(Rig.cardWrites(), before);
            verify(!view.cells.editing);
            keyClick("x");
            verify(!window.matrixShown);
        }

        function test_metersOnlyWhileInView() {
            compare(Mixer.metersWanted, true);
            main.showMinimized();
            compare(Mixer.metersWanted, false);
            main.showNormal();
            compare(Mixer.metersWanted, true);
            main.hide();
            compare(Mixer.metersWanted, false);
        }

        function test_title() {
            start();
            compare(child("title").text, "Mix to " + Mixer.pairNames[0]);
            Mixer.renamePair(2, 2, "Phones");
            Mixer.selectedPair = 1;
            compare(child("title").text, "Mix to Phones");
            Mixer.selectedPair = 0;
        }

        function test_rowKeys() {
            start();
            for (let row = 0; row < 3; ++row) {
                keyClick(String(row + 1));
                verify(!mixer().rows[row].expanded);
                keyClick(String(row + 1));
                verify(mixer().rows[row].expanded);
            }
            keyClick("m");
            verify(mixer().stripAround(main.activeFocusItem));
            // In a field they are text.
            mixer().rows[0].list.itemAtIndex(0).stripOf(0).editName();
            for (const c of "1 m")
                keyClick(c);
            keyClick(Qt.Key_Return);
            compare(Mixer.pairName(0, 0).slice(0, 3), "1 m");
            verify(mixer().rows[0].expanded);
        }

        function test_masters() {
            start();
            const mute = child("muteMaster"), solo = child("soloMaster"), clear = child("clearSolos");
            verify(mute.on && solo.on && !clear.visible);
            verify(!mute.holding && !solo.holding); // nothing to be coloured for
            Mixer.set("/input/5/mute", 1);
            verify(mute.holding && !solo.holding);
            mouseClick(mute);
            verify(!Mixer.muteMaster && !mute.on && !mute.holding);
            Mixer.set("/input/1/solo", 1);
            verify(solo.holding);
            Mixer.set("/playback/9/solo", 1);
            tryVerify(() => clear.visible && clear.width > 40);
            waitForRendering(main.contentItem);
            mouseClick(clear);
            compare(Mixer.soloCount, 0);
            verify(!clear.visible);
            mouseClick(solo);
            verify(!Mixer.soloMaster);
        }

        function test_serviceDiesInMidDrag() {
            start();
            const fader = findChild(mixer().rows[1].list.itemAtIndex(0), "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            Rig.stop();
            tryCompare(fader, "dragging", false);
            mouseMove(fader, 10, 90);
            mouseRelease(fader, 10, 90);
            Rig.start();
            tryCompare(main, "ready", true);
            compare(Mixer.cell(1, 0, 0), 1);
        }

        // Another program takes the focus between "-3" and "-30".
        function test_windowLosesFocusWhileTyping() {
            start();
            const field = findChild(mixer().rows[1].list.itemAtIndex(0), "level");
            mouseClick(field);
            keyClick("-");
            keyClick("3");
            const other = createTemporaryObject(otherWindow, null);
            other.requestActivate();
            tryCompare(other, "active", true);
            wait(50);
            compare(Mixer.cell(1, 0, 0), 1);
            main.requestActivate();
            tryCompare(main, "active", true);
            verify(field.editing);
            keyClick("0");
            keyClick(Qt.Key_Tab);
            compare(field.text, "-30.0");

            // A click elsewhere commits, also outside the mixer.
            mouseClick(field);
            keyClick("-");
            keyClick("6");
            mouseClick(child("muteMaster"));
            compare(field.text, "-6.0");
        }

        // The click that returns to the window may come before the window is active.
        function test_clickIntoTheInactiveWindowWhileTyping_data() {
            const pair = (row, i) => mixer().rows[row].list.itemAtIndex(i);
            return [
                { tag: "fader", item: () => findChild(pair(1, 3), "fader") },
                { tag: "output", item: () => findChild(pair(2, 2), "fader") },
                { tag: "same strip", item: () => findChild(pair(1, 0), "fader") },
                { tag: "outside the mixer", item: () => child("muteMaster") }
            ];
        }
        function test_clickIntoTheInactiveWindowWhileTyping(data) {
            start();
            Mixer.selectedPair = 0;
            const first = mixer().rows[1].list.itemAtIndex(0), field = findChild(first, "level");
            mouseClick(field);
            keyClick("-");
            keyClick("6");
            const other = createTemporaryObject(otherWindow, null);
            other.requestActivate();
            tryCompare(other, "active", true);
            wait(50);
            compare(Mixer.cell(1, 0, 0), 1);
            mouseClick(data.item());
            main.requestActivate();
            tryCompare(main, "active", true);
            wait(50);
            verify(!field.editing);
            Mixer.selectedPair = 0;
            compare(field.text, "-6.0");
            compare(Mixer.cell(1, 0, 4), 0); // the mix that was clicked on
            if (data.tag === "fader")
                compare(mixer().rows[1].focusedPair(), mixer().rows[1].list.itemAtIndex(3));
        }

        // --- The two views

        function matrix() { return child("matrix"); }
        function cellAt(row, column) {
            const cells = matrix().cells, m = cells.matrix;
            return cells.mapFromItem(m, m.columnX(column) + 10, m.rowY(row) + 10);
        }

        function test_switchingViews() {
            start();
            verify(mixer().visible && !matrix().visible);
            keyClick("x");
            verify(!mixer().visible && matrix().visible && matrix().cells.activeFocus);
            compare(child("title").text, "Every source, every output");
            verify(child("showMatrix").on && !child("showMixer").on);
            compare(Mixer.metersWanted, false);
            keyClick("x");
            verify(mixer().visible && !matrix().visible && mixer().activeFocus);
            compare(Mixer.metersWanted, true);
            mouseClick(child("showMatrix"));
            verify(matrix().visible && matrix().cells.activeFocus);
            keyClick("m");
            verify(mixer().visible && mixer().stripAround(main.activeFocusItem));
            mouseClick(child("showMatrix"));
            mouseClick(child("showMixer"));
            verify(mixer().visible);
        }

        function test_viewsKeepTheirPlace() {
            start();
            main.width = 900;
            main.height = 560;
            tryVerify(() => mixer().maxScrollX > 60 && matrix().maxScrollY > 200);
            mixer().scrollX = 55;
            matrix().scrollY = 190;
            for (let i = 0; i < 4; ++i) {
                keyClick("x");
                waitForRendering(main.contentItem);
                compare([mixer().scrollX, matrix().scrollY], [55, 190]);
            }
        }

        function test_digitsInTheMatrixAreLevels() {
            start();
            keyClick("x");
            for (const c of "-123")
                keyClick(c);
            verify(matrix().cells.editing);
            keyClick(Qt.Key_Escape);
            keyClick("1");
            verify(matrix().cells.editing);
            keyClick("x"); // text, too
            verify(matrix().visible);
            keyClick(Qt.Key_Return);
            for (const row of mixer().rows)
                verify(row.expanded);
            compare(Mixer.cell(0, 0, 0), 0);
        }

        function test_readoutInTheFooter() {
            start();
            keyClick("x");
            keyClick(Qt.Key_Right);
            compare(child("readout").text, matrix().readout);
            verify(child("readout").visible && matrix().readout !== "");
            keyClick("x");
            verify(!child("readout").visible);
        }

        // --- Leaving a view ends what goes on there

        function test_leavingTheMixerInMidDrag() {
            start();
            const fader = findChild(mixer().rows[1].list.itemAtIndex(0), "fader");
            mousePress(fader, 10, 50);
            mouseMove(fader, 10, 60);
            const level = Mixer.cell(1, 0, 0);
            verify(level < 1);
            keyClick("x");
            verify(!fader.dragging);
            const at = cellAt(5, 5);
            mouseMove(matrix().cells, at.x, at.y);
            mouseRelease(matrix().cells, at.x, at.y);
            compare(Mixer.cell(1, 0, 0), level);
            compare(Mixer.cell(0, 5, 5), 0);
        }

        function test_leavingTheMatrixInMidDrag() {
            start();
            keyClick("x");
            const cells = matrix().cells, at = cellAt(5, 5);
            mousePress(cells, at.x, at.y);
            mouseMove(cells, at.x, at.y - 50);
            const level = Mixer.cell(0, 5, 5);
            verify(cells.dragging && level > 0);
            main.showMatrix(false);
            verify(!cells.dragging);
            mouseMove(main.contentItem, 300, 300);
            mouseRelease(main.contentItem, 300, 300);
            compare(Mixer.cell(0, 5, 5), level);
            // A press that is still to become a click
            main.showMatrix(true);
            mousePress(cells, at.x, at.y);
            main.showMatrix(false);
            main.showMatrix(true);
            mouseRelease(cells, at.x, at.y);
            compare(Mixer.cell(0, 5, 5), level);
        }

        // A wheel that still turns when the view changes is not about what is there now.
        function test_changingViewsWhileTheWheelTurns() {
            start();
            Mixer.setCell(1, 0, 0, 0.5);
            const fader = findChild(mixer().rows[1].list.itemAtIndex(0), "fader");
            const cells = matrix().cells;
            for (let i = 0; i < 2; ++i) {
                keyClick("x");
                const level = Mixer.cell(1, 0, 0);
                if (matrix().visible) {
                    matrix().scrollY = 300;
                    const p = cells.mapFromItem(cells.matrix, 10, cells.matrix.rowY(26) + 10);
                    mouseWheel(cells, p.x, p.y, 0, 120);
                } else {
                    mouseWheel(fader, 10, 50, 0, 120);
                }
                compare(Mixer.cell(1, 0, 0), level);
            }
            wait(400);
            mouseWheel(fader, 10, 50, 0, 120);
            verify(Mixer.cell(1, 0, 0) > 0.5);
        }

        function test_leavingTheMatrixWhileTyping() {
            start();
            keyClick("x");
            for (const c of "-6")
                keyClick(c);
            mouseClick(child("showMixer")); // a click elsewhere
            verify(mixer().visible && !matrix().cells.editing);
            compare(Levels.text(Mixer.cell(0, 0, 0)), "-6.0");
        }

        function test_windowLosesFocusWhileTypingInTheMatrix() {
            start();
            keyClick("x");
            keyClick("-");
            keyClick("3");
            const other = createTemporaryObject(otherWindow, null);
            other.requestActivate();
            tryCompare(other, "active", true);
            wait(50);
            compare(Mixer.cell(0, 0, 0), 0);
            main.requestActivate();
            tryCompare(main, "active", true);
            verify(matrix().cells.editing);
            keyClick("0");
            keyClick(Qt.Key_Return);
            compare(Levels.text(Mixer.cell(0, 0, 0)), "-30.0");
        }

        function test_serviceDiesInTheMatrix() {
            start();
            keyClick("x");
            const cells = matrix().cells, at = cellAt(5, 5);
            mousePress(cells, at.x, at.y);
            Rig.stop();
            tryCompare(main, "ready", false);
            Rig.start();
            tryCompare(main, "ready", true);
            mouseRelease(cells, at.x, at.y);
            compare(Mixer.cell(0, 5, 5), 0);
            verify(matrix().visible);
            tryVerify(() => cells.activeFocus);
        }

        function test_sizes() {
            start();
            compare([main.width, main.height], [Math.min(1600, main.screen.width), Math.min(960, main.screen.height)]);
            main.width = 900;
            main.height = 560;
            waitForRendering(main.contentItem);
            verify(mixer().maxScrollX > 0 && mixer().maxScrollY > 0);
        }
    }
}
