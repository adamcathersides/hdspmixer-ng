// SPDX-License-Identifier: GPL-2.0-or-later
// The themes: whether each is complete and legible, and what choosing one does.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    Component {
        id: mainComponent
        Main { canDraw: true }
    }

    TestCase {
        name: "Themes"
        when: windowShown

        readonly property list<string> names: ["dark", "light", "contrast", "classic", "solarizedDark", "solarizedLight"]
        // Weak matrix cells are as they were before there were themes.
        readonly property var weakInDark: ({ "level in a cell": 2.7 })

        function init() {
            failOnWarning(/.?/);
            Look.resetMeters();
            Look.theme = "dark";
        }
        function cleanup() {
            Look.theme = "dark";
            Look.resetMeters();
        }

        function perTheme() { return names.map(name => ({ tag: name })); }
        function themeOf(name) {
            for (const theme of Theme.all)
                if (theme.name === name)
                    return theme;
            return null;
        }

        // --- Colours

        function channel(v) { return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); }
        function luminance(c) { return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b); }
        function contrast(a, b) {
            const x = luminance(a), y = luminance(b);
            return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
        }
        function mix(from, to, part) {
            return Qt.rgba(from.r + (to.r - from.r) * part, from.g + (to.g - from.g) * part, from.b + (to.b - from.b) * part, 1);
        }
        function over(below, above) { return mix(below, above, above.a); }
        function distance(a, b) { return Math.hypot(a.r - b.r, a.g - b.g, a.b - b.b); }
        // Each value by its name, those within the meter's and the matrix's, too.
        function valuesOf(theme) {
            const values = {};
            for (const [prefix, object] of [["", theme], ["meter.", theme.meter], ["matrix.", theme.matrix]])
                for (const key in object)
                    if (typeof object[key] !== "function" && key !== "objectName")
                        values[prefix + key] = object[key];
            return values;
        }

        function test_names() {
            compare(Array.from(Theme.all).map(theme => theme.name), names);
            for (const name of names) {
                Look.theme = name;
                compare(Theme.now, themeOf(name));
                verify(Theme.now.title !== "");
            }
        }

        function test_complete_data() { return perTheme(); }
        function test_complete(data) {
            const values = valuesOf(themeOf(data.tag)), dark = valuesOf(themeOf("dark"));
            compare(Object.keys(values), Object.keys(dark));
            verify(Object.keys(values).length > 50);
            for (const key in values) {
                compare(typeof values[key], typeof dark[key], key);
                if (values[key]?.r !== undefined)
                    verify(values[key].valid, key);
            }
            compare(values.hues.length, 13);
        }

        // Theme hands out what the chosen theme has.
        function test_handsOut_data() { return perTheme(); }
        function test_handsOut(data) {
            Look.theme = data.tag;
            const theme = themeOf(data.tag);
            for (const key in theme)
                if (typeof theme[key] !== "function" && !["objectName", "name", "title"].includes(key)) {
                    verify(Theme[key] !== undefined, key);
                    compare(String(Theme[key]), String(theme[key]), key);
                }
        }

        function test_contrast_data() { return perTheme(); }
        function test_contrast(data) {
            const t = themeOf(data.tag), wanted = data.tag === "contrast" ? 7 : 4.5;
            const least = {};
            function check(name, text, ground) {
                least[name] = Math.min(least[name] ?? 99, contrast(text, ground));
            }
            for (const ground of ["ground", "well", "strip", "raised", "hovered", "popup", "popupHover", "outputsGround", "outputStrip"])
                check("ink on " + ground, t.ink, t[ground]);
            for (const ground of ["ground", "well", "strip", "raised", "outputsGround"])
                check("dim on " + ground, t.dim, t[ground]);
            for (const ground of ["strip", "outputStrip"]) {
                check("faint on " + ground, t.faint, t[ground]);
                check("level on " + ground, t.levelInk, over(t[ground], t.levelGround));
                if (t.levelGround.a > 0)
                    check("off on " + ground, t.levelOff, over(t[ground], t.levelGround));
            }
            check("mute", t.muteInk, t.mute);
            check("solo", t.soloInk, t.solo);
            check("mute without effect", t.muteIdleInk, t.muteIdle);
            check("solo without effect", t.soloIdleInk, t.soloIdle);
            check("badge", t.badgeInk, t.badge);
            check("dim, mono or speaker B on", t.monitorInk, t.monitorOn);
            check("group on", t.groupInk, t.groupOn);
            check("ink on panel", t.ink, t.outputsGround);
            check("dim on panel", t.dim, t.outputsGround);
            for (const text of ["ink", "dim"])
                check(text + " on page", t[text], t.page);
            for (const text of ["ink", "dim", "error", "warning"])
                check(text + " on statusBar", t[text], t.statusBar);
            check("panelInk on panel", t.panelInk, t.outputsGround);
            if (t.bevel) { // what is written on the panel, and the lower ends of buttons
                check("edited", t.warning, t.outputsGround);
                check("dim on a button", t.dim, t.bevel.below(t.raised));
                for (const [ink, face] of [["muteInk", "mute"], ["soloInk", "solo"], ["groupInk", "groupOn"], ["monitorInk", "monitorOn"], ["soloIdleInk", "soloIdle"]])
                    check(ink + " on a button", t[ink], t.bevel.below(t[face]));
            }
            if (t.plate) {
                check("name", t.plate.ink, t.plate.ground);
                check("name, hot", t.plate.ink, t.plate.hot);
            }
            check("chosen", t.chosenInk, t.chosen);
            check("error", t.error, t.well);
            check("warning", t.warning, t.well);
            for (const hue of t.hues) {
                check("selected text", t.accentInk, hue);
                const selected = mix(t.strip, hue, t.selectedTint);
                check("ink on a selected output", t.ink, selected);
                check("faint on a selected output", t.selectedFaint, selected);
                check("level on a selected output", t.levelInk, over(selected, t.levelGround));
                for (const tint of [t.selectedTint, t.selectedHotTint])
                    check("ink on a selected column", t.ink, mix(t.ground, hue, tint));
                for (let part = 0; part <= 1; part += 0.125) {
                    const fill = mix(t.matrix.weak, hue, t.matrix.weakest + (1 - t.matrix.weakest) * part);
                    check("level in a cell", t.matrix.ink, fill);
                    // The shade is six layers.
                    let shaded = fill;
                    for (let i = 0; i < 6; ++i)
                        shaded = over(shaded, t.matrix.shade);
                    check("level in a silenced cell", t.matrix.silencedInk, shaded);
                }
            }
            const failed = [];
            for (const name in least) {
                console.info(data.tag + ": " + name + " " + least[name].toFixed(2));
                if (least[name] < (data.tag === "dark" && weakInDark[name] || wanted))
                    failed.push(name + " " + least[name].toFixed(2));
            }
            compare(failed, []);
        }

        function test_statesDiffer_data() { return perTheme(); }
        function test_statesDiffer(data) {
            const t = themeOf(data.tag);
            for (const [a, b] of [["mute", "solo"], ["mute", "raised"], ["solo", "raised"], ["chosen", "well"], ["error", "warning"], ["ready", "error"]])
                verify(distance(t[a], t[b]) > 0.12, a + " and " + b);
            for (const state of ["mute", "solo"]) { // without effect: neither on nor off
                verify(distance(t[state], t[state + "Idle"]) > 0.25, state);
                verify(distance(t.raised, t[state + "Idle"]) > 0.12, state);
            }
            verify(distance(t.mute, t.solo) > 0.35);
            verify(distance(t.meter.over, t.meter.unlit) > 0.5);
            verify(distance(t.meter.over, t.meter.well) > 0.5);
            verify(contrast(t.meter.line, t.meter.well) > 4.5);
            for (const ground of ["strip", "outputStrip"]) // the mark of a knob that waits
                verify(contrast(t.warning, t[ground]) > 3, ground);
            for (const bar of ["low", "mid", "high", "top"])
                verify(contrast(t.meter[bar], t.meter.unlit) > 2.4, bar);
            for (const hue of t.hues) {
                verify(contrast(hue, t.strip) > 2.8, hue);
                const selected = mix(t.strip, hue, t.selectedTint);
                verify(distance(selected, t.outputStrip) > 0.08 || t.selectedLine > 0, hue);
            }
        }

        // Main is blue in every theme, and so on.
        function test_outputsKeepTheirHue_data() { return perTheme(); }
        function test_outputsKeepTheirHue(data) {
            const dark = themeOf("dark").hues, hues = themeOf(data.tag).hues;
            for (let i = 0; i < 12; ++i) { // the last is grey
                const off = Math.abs(hues[i].hslHue - dark[i].hslHue) * 360;
                verify(Math.min(off, 360 - off) < 40, i + ": " + hues[i] + " for " + dark[i]);
            }
        }

        function test_solarized() {
            const dark = themeOf("solarizedDark"), light = themeOf("solarizedLight");
            const is = (color, hex) => compare(String(color), hex);
            is(dark.ground, "#002b36");
            is(dark.strip, "#073642");
            is(light.ground, "#eee8d5");
            is(light.strip, "#fdf6e3");
            for (const theme of [dark, light]) {
                const own = ["#268bd2", "#6c71c4", "#cb4b16", "#2aa198", "#d33682", "#859900", "#b58900"];
                own.forEach((hex, i) => is(theme.hues[i], hex));
                is(theme.mute, "#dc322f");
                is(theme.solo, "#b58900");
            }
        }

        // --- Choosing one

        // At once and everywhere, and nothing else happens.
        function test_switching() {
            Rig.start();
            const main = createTemporaryObject(mainComponent, null);
            main.width = 1500;
            main.height = 900;
            tryCompare(main, "ready", true);
            Mixer.set("/input/1/send/1/level", 0.5);
            Mixer.set("/input/3/mute", 1);
            Mixer.selectedPair = 1;
            const mixer = findChild(main.contentItem, "mixer");
            mixer.scrollX = 100;
            const strips = [mixer.stripOf(0, 4), mixer.stripOf(2, 3)];
            const fader = findChild(strips[0], "fader"), meter = findChild(strips[0], "meter");
            fader.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => Qt.colorEqual(mixer.accent, Theme.hue(1))); // has faded
            wait(300);
            const writes = Rig.cardWrites(), place = strips[0].mapToItem(null, 0, 0);
            const before = JSON.stringify([mixer.scrollX, mixer.scrollY, fader.position]), height = meter.height;
            for (const name of names.concat("dark")) {
                Look.theme = name;
                // No fade, or parts of the window would lag behind others.
                verify(Qt.colorEqual(main.color, Theme.ground));
                verify(Qt.colorEqual(mixer.accent, Theme.hue(1)));
                verify(Qt.colorEqual(findChild(strips[0], "mute").background.shown, Theme.raised), name);
                verify(Qt.colorEqual(strips[1].accent, Theme.hue(1)));
                compare(meter.colors, themeOf(name).meter);
                waitForRendering(main.contentItem, 200);
                compare(mixer.stripOf(0, 4), strips[0]);
                compare(mixer.stripOf(2, 3), strips[1]);
                compare(strips[0].mapToItem(null, 0, 0), place);
                verify(fader.activeFocus);
                compare(JSON.stringify([mixer.scrollX, mixer.scrollY, fader.position]), before);
                verify(name === "classic" || meter.height === height);
            }
            compare(Theme.transition, 120);
            compare(Rig.cardWrites(), writes);
            compare(Mixer.selectedPair, 1);
            main.destroy();
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }

        // In the middle of a drag, which goes on.
        function test_switchingWhileDragging() {
            Rig.start();
            const main = createTemporaryObject(mainComponent, null);
            main.width = 1500;
            main.height = 900;
            main.requestActivate();
            tryCompare(main, "ready", true);
            const fader = findChild(findChild(main.contentItem, "mixer").stripOf(0, 0), "fader");
            fader.edited(0.5);
            waitForRendering(main.contentItem);
            mousePress(fader, fader.width / 2, fader.height / 2);
            mouseMove(fader, fader.width / 2, fader.height / 2 - 30);
            verify(fader.dragging);
            const at = fader.shownPosition;
            Look.theme = "light";
            verify(fader.dragging);
            compare(fader.shownPosition, at);
            mouseMove(fader, fader.width / 2, fader.height / 2 - 50);
            verify(fader.shownPosition > at);
            mouseRelease(fader);
            main.destroy();
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }
    }
}
