// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import Hdspmixer

Item {
    width: 400
    height: 400

    Component {
        id: faderComponent
        Fader {
            property int starts: 0
            property int ends: 0
            property int edits: 0
            x: 100
            y: 50
            width: 40
            height: 220 // 200 of travel
            position: 0.5
            defaultPosition: Levels.toPosition(1, maxLevel)
            onEditStarted: ++starts
            onEditFinished: ++ends
            onEdited: value => { ++edits; position = value; }
        }
    }
    Component {
        id: levelComponent
        LevelField {
            property var results: []
            x: 20; y: 20; width: 60
            level: 1
            onEdited: value => results.push(value)
        }
    }
    Component {
        id: nameComponent
        NameField {
            property var results: []
            x: 20; y: 20; width: 60
            text: "Kick"
            originalName: "ADAT1 5"
            onCommitted: value => results.push(value)
        }
    }
    Component {
        id: panComponent
        PanControl {
            property int starts: 0
            property int ends: 0
            property var results: []
            x: 20; y: 20; width: 107 // markers move 100
            onEditStarted: ++starts
            onEditFinished: ++ends
            onEdited: value => { results.push(value); this.value = value; }
        }
    }

    TestCase {
        name: "Controls"
        when: windowShown

        function init() { failOnWarning(/.?/); }

        function handleY(fader) { return findChild(fader, "handle").y; }
        function db(fader) { return 20 * Math.log10(Levels.fromPosition(fader.position, fader.maxLevel)); }
        function near(actual, expected, margin = 1e-6) {
            verify(Math.abs(actual - expected) < margin, actual + " is not " + expected);
        }

        function test_dragMovesWithThePointer() {
            const fader = createTemporaryObject(faderComponent, parent);
            const y = handleY(fader);
            mousePress(fader, 20, y + 10);
            compare(fader.starts, 1);
            compare(fader.edits, 0);
            mouseMove(fader, 20, y + 10 + 20);
            compare(handleY(fader), y + 20);
            mouseMove(fader, 20, y + 10 + 50);
            compare(handleY(fader), y + 50);
            near(fader.position, 0.25);
            compare(fader.ends, 0);
            mouseRelease(fader, 20, y + 10 + 50);
            compare(fader.starts, 1);
            compare(fader.ends, 1);
        }

        function test_followsThePointerWhateverTheModelSays() {
            const fader = createTemporaryObject(faderComponent, parent);
            const y = handleY(fader);
            mousePress(fader, 20, y);
            mouseMove(fader, 20, y + 30);
            fader.position = 0.9; // a late answer
            compare(handleY(fader), y + 30);
            mouseRelease(fader, 20, y + 30);
            compare(fader.shownPosition, 0.9);
        }

        function test_pressDoesNotJump_data() {
            return [{ tag: "track above", y: 5 }, { tag: "track below", y: 215 }, { tag: "handle", y: 112 }];
        }
        function test_pressDoesNotJump(data) {
            const fader = createTemporaryObject(faderComponent, parent);
            const y = handleY(fader), to = data.y < 110 ? 10 : -10;
            mousePress(fader, 20, data.y);
            compare(handleY(fader), y);
            compare(fader.edits, 0);
            mouseMove(fader, 20, data.y + to); // relative
            compare(handleY(fader), y + to);
            mouseRelease(fader, 20, data.y + to);
        }

        function test_shiftIsFine() {
            const fader = createTemporaryObject(faderComponent, parent);
            mousePress(fader, 20, 110);
            mouseMove(fader, 20, 160, -1, Qt.LeftButton, Qt.ShiftModifier);
            near(fader.position, 0.5 - 0.025);
            mouseMove(fader, 20, 170); // from there on in full
            near(fader.position, 0.5 - 0.075);
            mouseRelease(fader, 20, 170);
        }

        // Past an end the handle waits for the pointer to come back.
        function test_staysUnderThePointerPastTheEnd() {
            const fader = createTemporaryObject(faderComponent, parent);
            mousePress(fader, 20, 110);
            mouseMove(fader, 20, -90);
            compare(fader.position, 1);
            mouseMove(fader, 20, -20);
            compare(fader.position, 1);
            mouseMove(fader, 20, 60);
            near(fader.position, 0.75);
            mouseRelease(fader, 20, 60);
        }

        function test_doubleClickIsZeroDb_data() {
            return [{ tag: "send", maxLevel: 2 }, { tag: "output", maxLevel: 1 }];
        }
        function test_doubleClickIsZeroDb(data) {
            const fader = createTemporaryObject(faderComponent, parent, { maxLevel: data.maxLevel });
            mouseDoubleClickSequence(fader, 20, 110);
            near(db(fader), 0);
            compare(fader.starts, fader.ends);
            compare(fader.dragging, false);
        }

        // Then its second press is like any other, and can drag.
        function test_doubleClickSwitchedOff() {
            Look.faderDoubleClick = false;
            const fader = createTemporaryObject(faderComponent, parent);
            mouseDoubleClickSequence(fader, 20, 110);
            compare(fader.position, 0.5);
            compare(fader.starts, fader.ends);
            wait(Application.styleHints.mouseDoubleClickInterval + 50);
            mouseClick(fader, 20, 110);
            mousePress(fader, 20, 110);
            mouseMove(fader, 20, 130);
            near(fader.position, 0.4);
            mouseRelease(fader, 20, 130);
            compare(fader.dragging, false);
            // A pan still goes to the middle.
            const pan = createTemporaryObject(panComponent, parent, { value: 0.2 });
            mouseDoubleClickSequence(pan, 20, 6);
            Look.faderDoubleClick = true;
            compare(pan.value, 0.5);
        }

        function test_wheel() {
            const fader = createTemporaryObject(faderComponent, parent);
            const before = db(fader);
            mouseWheel(fader, 20, 110, 0, 120);
            near(db(fader), before + 0.5);
            mouseWheel(fader, 20, 110, 0, -240);
            near(db(fader), before - 0.5);
            mouseWheel(fader, 20, 110, 0, 120, Qt.NoButton, Qt.ShiftModifier);
            near(db(fader), before - 0.4);
            const now = fader.position;
            mouseWheel(fader, 20, 110, 120, 0); // sideways
            fader.wheelAdjusts = false;
            mouseWheel(fader, 20, 110, 0, 120);
            compare(fader.position, now);
        }

        function test_keys() {
            const fader = createTemporaryObject(faderComponent, parent);
            fader.forceActiveFocus(Qt.TabFocusReason);
            verify(fader.visualFocus);
            const before = db(fader);
            keyClick(Qt.Key_Up);
            near(db(fader), before + 0.5);
            keyClick(Qt.Key_Down, Qt.ShiftModifier);
            near(db(fader), before + 0.4);
            keyClick(Qt.Key_PageDown);
            near(db(fader), before - 2.6);
            keyClick(Qt.Key_Home);
            near(db(fader), 0);
            mouseClick(fader, 20, 110);
            verify(!fader.visualFocus);
        }

        function test_cancelledDragEnds_data() {
            return [{ tag: "disabled", property: "enabled" }, { tag: "hidden", property: "visible" }];
        }
        function test_cancelledDragEnds(data) {
            const fader = createTemporaryObject(faderComponent, parent);
            mousePress(fader, 20, 110);
            mouseMove(fader, 20, 120);
            fader[data.property] = false;
            compare(fader.ends, 1);
            const edits = fader.edits;
            mouseMove(fader, 20, 140);
            compare(fader.edits, edits);
            mouseRelease(fader, 20, 140);
            compare(fader.ends, 1);
        }

        function type(text) {
            for (const c of text)
                keyClick(c);
        }

        function test_typedLevel_data() {
            return [
                { tag: "-6", typed: "-6", db: -6 },
                { tag: "-inf", typed: "-inf", db: -Infinity },
                { tag: "abc", typed: "abc", db: undefined },
                { tag: "nothing", typed: "", db: undefined }
            ];
        }
        function test_typedLevel(data) {
            const field = createTemporaryObject(levelComponent, parent);
            compare(field.text, "0.0");
            mouseClick(field);
            verify(field.editing);
            type(data.typed);
            keyClick(Qt.Key_Return);
            verify(!field.editing);
            compare(field.results.length, data.db === undefined ? 0 : 1);
            if (data.db !== undefined)
                compare(Levels.text(field.results[0]), data.db === -6 ? "-6.0" : "off");
            verify(field.activeFocus); // so that keys go on from here
        }

        function test_nameIsCommittedOnEnter() {
            const field = createTemporaryObject(nameComponent, parent);
            mouseClick(field);
            verify(!field.editing);
            wait(Qt.styleHints.mouseDoubleClickInterval + 50);
            mouseDoubleClickSequence(field);
            verify(field.editing);
            type("Bass 1");
            keyClick(Qt.Key_Enter);
            compare(field.results, ["Bass 1"]);
            verify(!field.editing);
        }

        function test_escapeCancels() {
            const field = createTemporaryObject(nameComponent, parent);
            field.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            verify(field.editing);
            type("x");
            keyClick(Qt.Key_Escape);
            verify(!field.editing);
            compare(field.results, []);
            compare(field.text, "Kick");
            verify(field.visualFocus);
        }

        function test_leavingCommits() {
            const field = createTemporaryObject(nameComponent, parent);
            const fader = createTemporaryObject(faderComponent, parent);
            field.edit();
            type("x");
            mouseClick(fader, 20, 110);
            verify(!field.editing);
            compare(field.results, ["x"]);
        }

        function test_longName() {
            const field = createTemporaryObject(nameComponent, parent, { text: "W".repeat(64) });
            verify(field.truncated);
            mouseMove(field, 5, 5);
            tryCompare(Tips, "visible", true, 2000);
            compare(Tips.text, "W".repeat(64) + "\nADAT1 5");
            mouseMove(field, 5, 200);
            compare(Tips.visible, false);
        }

        function test_pan() {
            const pan = createTemporaryObject(panComponent, parent);
            const marker = findChild(pan, "marker"), x = marker.x;
            mousePress(pan, 90, 6);
            compare(pan.results.length, 0);
            mouseMove(pan, 70, 6);
            compare(marker.x, x - 20);
            near(pan.value, 0.3);
            mouseRelease(pan, 70, 6);
            compare([pan.starts, pan.ends], [1, 1]);
            compare(pan.text, "Left 40%");
            mouseDoubleClickSequence(pan, 20, 6);
            compare(pan.value, 0.5);
        }

        // Whichever marker is held goes with the pointer, the other against it.
        function test_stereoWidth_data() {
            return [{ tag: "first marker", from: 23, by: 10 }, { tag: "partner's marker", from: 83, by: -10 }];
        }
        function test_stereoWidth(data) {
            const pan = createTemporaryObject(panComponent, parent, { stereo: true, value: 0.2, partnerValue: 0.8 });
            const own = findChild(pan, "marker"), other = findChild(pan, "partnerMarker");
            const x = own.x, partnerX = other.x;
            compare(pan.text, "Width 60%");
            mousePress(pan, data.from, 6);
            mouseMove(pan, data.from + data.by, 6);
            compare(own.x, x + 10);
            compare(other.x, partnerX - 10);
            near(pan.value, 0.3);
            mouseRelease(pan, data.from + data.by, 6);
            mouseDoubleClickSequence(pan, 50, 6);
            compare(pan.value, 0);
        }
    }
}
