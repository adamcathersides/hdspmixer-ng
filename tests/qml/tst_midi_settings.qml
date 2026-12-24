// SPDX-License-Identifier: GPL-2.0-or-later
// The mapping list on the settings page.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    name: "MidiSettings"

    readonly property string box: "Knob box: MIDI 1"
    readonly property string keys: "Keyboard: Port 1"

    function part() { return child("midiSettings"); }
    function row(id) { return findChild(part(), "mapping" + id); }
    function inRow(id, name) { return findChild(row(id), name); }
    // Those that are shown of a row's choices
    function choices(id) {
        const all = [];
        const visit = item => {
            if (item instanceof ChoiceRow && item.visible)
                all.push(item.name);
            for (const c of item.children)
                visit(c);
        };
        visit(row(id));
        return all.join();
    }
    function learn(path, number, type, options, device) {
        Mixer.learn(path);
        tryVerify(() => Rig.learning() === path);
        const id = Rig.move(number, type ?? "cc", options ?? {}, device ?? box);
        tryVerify(() => Mixer.midi.learnedId === id);
        return id;
    }
    function open() {
        child("settingsPage").show();
        tryCompare(child("settingsPage"), "opacity", 1);
        waitForRendering(main.contentItem, 200);
    }
    function unfold(id) {
        inRow(id, "mappingHead").activated();
        tryVerify(() => row(id).unfolded);
        waitForRendering(main.contentItem, 200);
        const page = child("settingsPage"); // all of it can be seen
        tryVerify(() => row(id).mapToItem(page, 0, row(id).height).y <= page.height && row(id).mapToItem(page, 0, 0).y >= 0);
    }
    function option(id, name) { return Rig.mappings()[id - 1][name]; }

    function test_empty() {
        open();
        const names = findChild(part(), "midiDevice");
        compare(names.text, box); // there, and with nothing to do yet
        verify(!findChild(part(), "midiProblem").visible);
        Rig.setMidiDevices([], "MIDI is not available on this system.");
        tryCompare(findChild(part(), "midiProblem"), "visible", true);
        tryVerify(() => !findChild(part(), "midiDevice"));
    }

    function test_rows() {
        learn("/input/8/mute", 60, "note", {}, keys);
        learn("/input/1/send/1/level", 7);
        open();
        compare(inRow(2, "mappingTarget").text, "ADAT1 1, mix to ADAT1 1+2");
        compare(inRow(2, "mappingState").text, "CC 7, channel 1");
        compare(inRow(2, "mappingHead").Accessible.name, "CC 7, channel 1 of " + box + ": ADAT1 1, mix to ADAT1 1+2");
        compare(inRow(2, "midiDevice").text, box);
        compare(inRow(1, "midiDevice").text, keys + " (not connected)");
        Rig.setDoubleSpeed(true); // four channels for each port
        tryVerify(() => inRow(1, "mappingState").text === "Note 60, channel 1. Unavailable at this sample rate.");
        compare(inRow(1, "mappingTarget").text, "Mute ADAT1 8");
        tryVerify(() => inRow(2, "mappingState").text === "CC 7, channel 1");
    }

    function withoutTip(item) {
        if (!item.visible)
            return [];
        const own = item instanceof ToggleButton && item.tip === "" ? [item.objectName || item.text] : [];
        return Array.from(item.children).reduce((all, c) => all.concat(withoutTip(c)), own);
    }
    function test_everyChoiceHasATip() {
        const knob = learn("/input/1/send/1/level", 7), endless = learn("/input/2/send/1/level", 8, "cc", { encoder: "offset" }),
              button = learn("/input/8/mute", 60, "note");
        open();
        for (const id of [knob, endless, button]) {
            unfold(id);
            compare(withoutTip(row(id)).join(), "mappingHead"); // it says that only while it is folded
        }
        unfold(knob);
        compare(findChild(row(knob), "knob=false").text, "Absolute");
        compare(findChild(row(knob), "knob=true").text, "Relative");
    }

    // Only what makes sense
    function test_choices_data() {
        return [{ tag: "level", path: "/output/1/level", number: 7, choices: "knob,pickup" },
                { tag: "endless", path: "/input/1/send/1/pan", number: 7, options: { encoder: "signBit" }, choices: "knob,encoder" },
                { tag: "14 bit", path: "/output/1/level", number: 7, type: "cc14", choices: "pickup" },
                { tag: "switch", path: "/master/dim", number: 7, choices: "button" },
                { tag: "talk", path: "/talkback/on", number: 60, type: "note", choices: "" },
                { tag: "action", path: "/undo", number: 60, type: "note", choices: "" }];
    }
    function test_choices(data) {
        const id = learn(data.path, data.number, data.type, data.options);
        open();
        unfold(id);
        compare(choices(id), data.choices);
        verify(inRow(id, "removeMapping").visible);
    }

    function test_editing() {
        learn("/input/1/send/1/level", 7);
        learn("/master/dim", 8);
        const writes = Rig.cardWrites();
        open();
        unfold(1);
        mouseClick(inRow(1, "pickup=jump"));
        tryVerify(() => option(1, "pickup") === "jump");
        verify(inRow(1, "pickup=jump").on);
        mouseClick(inRow(1, "knob=true"));
        tryVerify(() => option(1, "encoder") === "twosComplement");
        waitForRendering(main.contentItem, 200);
        for (const encoder of ["offset", "signBit", "signBitReversed", "twosComplement"]) {
            mouseClick(inRow(1, "encoder=" + encoder));
            tryVerify(() => option(1, "encoder") === encoder);
        }
        mouseClick(inRow(1, "knob=false"));
        tryVerify(() => option(1, "encoder") === "absolute");
        compare(option(1, "pickup"), "jump");
        // One at a time is open.
        unfold(2);
        verify(!row(1).unfolded);
        inRow(2, "button=toggle").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        tryVerify(() => option(2, "button") === "follow");
        verify(inRow(2, "button=follow").activeFocus);
        compare(Rig.cardWrites(), writes);
    }

    function test_removing() {
        learn("/master/dim", 7);
        learn("/master/mono", 8);
        open();
        for (const id of [1, 2]) {
            unfold(id);
            const button = inRow(id, "removeMapping");
            button.forceActiveFocus(Qt.TabFocusReason);
            compare(button.Accessible.name, "Remove CC " + (6 + id) + ", channel 1 for " + (id === 1 ? "Dim" : "Mono"));
            keyClick(Qt.Key_Space);
            tryVerify(() => Rig.mappings().length === 2 - id);
            tryVerify(() => !row(id));
            verify(main.activeFocusItem.visualFocus); // somewhere near
        }
        tryVerify(() => findChild(part(), "midiDevice")?.text === box); // still there
        keyClick(Qt.Key_Escape);
        compare(child("settingsPage").open, false);
    }

    function test_feedback() {
        learn("/master/dim", 7);
        open();
        const button = inRow(1, "midiFeedback");
        verify(button.on && button.visible);
        compare(button.Accessible.name, "Send feedback to " + box);
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryVerify(() => !button.on);
        verify(button.activeFocus);
        mouseClick(button);
        tryVerify(() => button.on);
        // Nothing to switch at a device that is not there
        Rig.setMidiDevices([]);
        tryVerify(() => !button.visible);
    }

    // Every control is within the page, in every theme and by keyboard.
    function test_fits_data() {
        return ["dark", "light", "contrast", "classic", "solarizedDark", "solarizedLight"].map(name => ({ tag: name }));
    }
    function test_fits(data) {
        Look.theme = data.tag;
        main.width = 1280;
        main.height = 720;
        Mixer.rename(0, 0, "A rather long name for one microphone, as people do have them");
        const id = learn("/input/1/send/1/level", 7, "cc", { encoder: "offset" });
        open();
        const head = inRow(id, "mappingHead");
        head.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryVerify(() => row(id).unfolded);
        waitForRendering(main.contentItem, 200);
        const page = child("settingsPage");
        for (const name of ["knob=true", "encoder=offset", "removeMapping"]) {
            keyClick(Qt.Key_Tab);
            const item = inRow(id, name), at = item.mapToItem(page, 0, 0);
            verify(item.activeFocus, name);
            verify(at.x >= 0 && at.x + item.width <= page.width && at.y >= 44 && at.y + item.height <= page.height, name);
        }
        for (const name of ["encoder=twosComplement", "encoder=signBitReversed", "knob=false", "knob=true"])
            verify(inRow(id, name).width >= inRow(id, name).contentItem.implicitWidth, name);
        verify(!inRow(id, "mappingTarget").truncated);
        Look.theme = "dark";
    }
}
