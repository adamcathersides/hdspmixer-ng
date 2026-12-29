// SPDX-License-Identifier: GPL-2.0-or-later
// The part of the settings page about the web interface, with the real service on the
// loopback. What it has in common with that about OSC is tested there.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    WindowCase {
        name: "Web"

        readonly property string key: "0123456789abcdef0123456789abcdef"

        function press(name) {
            const item = child(name);
            verify(item && item.visible, name);
            item.forceActiveFocus(Qt.TabFocusReason);
            waitForRendering(main.contentItem, 100);
            keyClick(Qt.Key_Space);
        }
        function turnOn() {
            keyClick(",", Qt.ControlModifier);
            tryCompare(child("settingsPage"), "opacity", 1);
            press("webOn");
            tryVerify(() => child("webChoice0") !== null);
            press("webChoice0");
            tryCompare(Mixer.web, "state", "listening");
        }

        function test_onAndOff() {
            turnOn();
            verify(Rig.webIsOn() && !Rig.oscIsOn());
            verify(child("webState").text.includes("http://" + Mixer.web.address));
            verify(child("webHint").visible);
            press("webOn");
            tryVerify(() => !Rig.webIsOn());
            verify(!child("webState").visible);
        }

        function test_allowAndRemove() {
            turnOn();
            Rig.browse(key);
            tryCompare(Mixer.web.waiting, "length", 1);
            const code = Mixer.web.waiting[0].code;
            verify(!child("webHint").visible);
            press("webAllow " + code);
            tryCompare(Mixer.web.browsers, "length", 1);
            compare(Mixer.web.waiting.length, 0);
            compare(Mixer.web.browsers[0].name, "Chrome on Android, 127.0.0.1");
            verify(Mixer.web.browsers[0].present);
            verify(main.activeFocusItem !== null);
            press("webRemove " + Mixer.web.browsers[0].id);
            tryCompare(Mixer.web.browsers, "length", 0);
        }

        // The page gets every colour that it uses, and shows the dark ones until then.
        function test_colors_data() { return Theme.all.map(theme => ({ tag: theme.name })); }
        function test_colors(data) {
            Look.theme = data.tag;
            const wanted = Theme.webColors();
            compare(wanted.ground, String(Theme.ground));
            tryVerify(() => Rig.webColors().ground === wanted.ground);
            compare(Object.assign({}, Rig.webColors()), wanted);
            const root = Rig.webStyle().match(/:root \{([^}]*)\}/)[1], own = {};
            root.replace(/--(\w+): (#[0-9a-f]+);/g, (all, name, color) => { own[name] = color; });
            compare(Object.keys(own).sort(), Object.keys(wanted).sort());
            if (data.tag === "dark")
                compare(own, wanted);
            // The page has all themes to choose from.
            const there = Rig.webThemes().match(new RegExp(data.tag + ": \\{ title: '([^']*)', colors: \\{([^}]*)\\}"));
            compare(there[1], Theme.now.title);
            const colors = {};
            there[2].replace(/(\w+): '(#[0-9a-f]+)'/g, (all, name, color) => { colors[name] = color; });
            compare(colors, wanted);
            Look.theme = "dark";
        }

        function test_fits_data() { return Theme.all.map(theme => ({ tag: theme.name })); }
        function test_fits(data) {
            Look.theme = data.tag;
            main.width = 1280;
            main.height = 720;
            turnOn();
            Rig.browse(key);
            tryCompare(Mixer.web.waiting, "length", 1);
            waitForRendering(main.contentItem);
            const part = child("webSetting");
            const check = item => {
                if (!item.visible)
                    return;
                if (item.text !== undefined && item.wrapMode === Text.NoWrap && item.width > 0) {
                    const left = item.mapToItem(part, 0, 0).x;
                    verify(left >= -0.5 && left + item.implicitWidth <= part.width + 10.5, item.text);
                    verify(item.implicitWidth <= item.width + 0.5, item.text);
                }
                for (const inner of item.children)
                    check(inner);
            };
            check(part);
            Look.theme = "dark";
        }
    }
}
