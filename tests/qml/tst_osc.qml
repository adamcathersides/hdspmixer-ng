// SPDX-License-Identifier: GPL-2.0-or-later
// The part of the settings page about OSC, with the real service on the loopback.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    WindowCase {
        name: "Osc"

        function open() {
            keyClick(",", Qt.ControlModifier);
            tryCompare(child("settingsPage"), "opacity", 1);
            waitForRendering(main.contentItem);
        }
        function press(name) {
            const item = child(name);
            verify(item && item.visible, name);
            item.forceActiveFocus(Qt.TabFocusReason);
            waitForRendering(main.contentItem, 100);
            keyClick(Qt.Key_Space);
        }
        function turnOn() {
            open();
            press("oscOn");
            tryVerify(() => child("oscChoice0") !== null);
            press("oscChoice0");
            tryCompare(Mixer.osc, "state", "listening");
        }

        function test_nothingBeforeANetworkIsChosen() {
            open();
            verify(!child("oscOn").on);
            press("oscOn");
            verify(child("oscChoices").visible);
            wait(50);
            // All of it is in sight, without scrolling.
            const last = child("oscChoice2");
            tryVerify(() => last.mapToItem(child("settingsPage"), 0, last.height).y <= child("settingsPage").height);
            verify(!Rig.oscIsOn());
            compare(child("oscChoice0").text, "127.0.0.1 (eth0)");
            compare(child("oscChoice2").text, "This computer only");
            for (const index of [0, 1, 2])
                verify(!child("oscChoice" + index).on);

            child("oscChoice1").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Escape);
            verify(child("settingsPage").open);
            verify(!child("oscOn").on && !child("oscChoices").visible);
            verify(child("oscOn").activeFocus);
            press("oscOn");
            keyClick(Qt.Key_Escape);
            keyClick(Qt.Key_Escape);
            verify(!child("settingsPage").open);
            verify(!Rig.oscIsOn());
        }

        function test_onAndOff() {
            turnOn();
            verify(Rig.oscIsOn());
            verify(child("oscOn").activeFocus);
            verify(child("oscState").text.includes("127.0.0.1"));
            verify(child("oscState").text.includes(Mixer.osc.port));
            verify(child("oscSilence").visible && child("oscNobody").visible);
            press("oscOn");
            tryVerify(() => !Rig.oscIsOn());
            verify(!child("oscState").visible);
        }

        function test_aNetworkThatCannotBeUsed() {
            open();
            press("oscOn");
            tryVerify(() => child("oscChoice1") !== null);
            press("oscChoice1");
            tryCompare(Mixer.osc, "state", "failed");
            verify(child("oscProblem").visible);
            press("oscOtherNetwork");
            verify(child("oscChoices").visible);
            tryVerify(() => child("oscChoice1").on);
            press("oscChoice0");
            tryCompare(Mixer.osc, "state", "listening");
        }

        function test_allowAndRemove() {
            turnOn();
            Rig.sayOsc("127.0.0.9");
            tryVerify(() => child("oscAllow 127.0.0.9") !== null);
            verify(!child("oscSilence").visible && !child("oscNobody").visible);
            press("oscAllow 127.0.0.9");
            tryVerify(() => child("oscFeedback 127.0.0.9") !== null);
            compare(Mixer.osc.strangers.length, 0);
            verify(main.activeFocusItem !== null);

            const field = child("oscFeedback 127.0.0.9");
            compare(field.text, "");
            field.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            type("90");
            keyClick(Qt.Key_Return);
            compare(Mixer.osc.devices[0].feedbackPort, 0);
            field.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Return);
            type("90");
            Rig.sayOsc("127.0.0.10"); // while somebody types
            tryCompare(Mixer.osc.strangers, "length", 1);
            type("00");
            keyClick(Qt.Key_Return);
            compare(Mixer.osc.devices[0].feedbackPort, 9000);

            press("oscRemove 127.0.0.9");
            compare(Mixer.osc.devices.length, 0);
            Rig.sayOsc("127.0.0.9");
            tryCompare(Mixer.osc.strangers, "length", 2);
            press("oscAny");
            tryCompare(Mixer.osc.strangers, "length", 0);
            verify(Mixer.osc.anyDevice);
        }

        function test_pickup() {
            turnOn();
            const first = child("oscPickup=untold");
            verify(first.on);
            first.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Right);
            compare(Mixer.osc.pickup, "never");
            verify(child("oscPickup=never").activeFocus);
            wait(100);
            compare(Mixer.osc.pickup, "never");
        }

        function test_fits_data() { return Theme.all.map(theme => ({ tag: theme.name })); }
        function test_fits(data) {
            Look.theme = data.tag;
            main.width = 1280;
            main.height = 720;
            turnOn();
            Mixer.osc.allow("127.100.100.100");
            Mixer.osc.setFeedbackPort("127.100.100.100", 65535);
            Rig.sayOsc("127.100.100.200");
            tryCompare(Mixer.osc.strangers, "length", 1);
            waitForRendering(main.contentItem);
            const part = child("oscSetting");
            const check = item => {
                if (!item.visible)
                    return;
                if (item.text !== undefined && item.implicitWidth > 0 && item.wrapMode !== undefined && item.wrapMode === Text.NoWrap && item.width > 0) {
                    const left = item.mapToItem(part, 0, 0).x;
                    verify(left >= -0.5 && left + item.implicitWidth <= part.width + 10.5, item.text + " " + left + " " + item.implicitWidth);
                    verify(item.implicitWidth <= item.width + 0.5, item.text);
                }
                for (const inner of item.children)
                    check(inner);
            };
            check(part);
            // The two in each device's row
            const row = child("oscDevice 127.100.100.100");
            verify(row.children[0].width <= row.children[1].x, "address and port");
            Look.theme = "dark";
        }
    }
}
