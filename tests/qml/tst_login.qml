// SPDX-License-Identifier: GPL-2.0-or-later
// Whether to start at login: the question in the window, and the setting. The
// systemctl here is a script of the rig's.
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
        name: "Login"
        when: windowShown

        readonly property string enable: "--user enable hdspmixerd.service"
        readonly property string disable: "--user disable hdspmixerd.service"
        property Main main: null

        function init() {
            failOnWarning(/.?/);
            main = createTemporaryObject(mainComponent, null);
            main.width = 1500;
            main.height = 900;
            main.requestActivate();
            tryCompare(main, "active", true);
        }
        function cleanup() {
            tryCompare(LoginStart, "busy", false);
            Rig.clearSystemd();
            tryCompare(LoginStart, "available", false);
            Rig.stop();
            tryCompare(Mixer, "connected", false);
        }
        function child(name) { return findChild(main.contentItem, name); }
        function mixer() { return child("mixer"); }
        function question() { return child("loginQuestion"); }
        function setting() { return child("loginSetting"); }
        function fader() { return findChild(mixer().stripOf(1, 2), "fader"); }
        function start() {
            Rig.start();
            tryCompare(main, "ready", true);
            mixer().forceActiveFocus();
            waitForRendering(main.contentItem);
        }
        function startAsking() {
            Rig.putSystemd("disabled");
            start();
            tryCompare(question(), "visible", true);
            waitForRendering(main.contentItem);
        }
        function openSettings() {
            keyClick(",", Qt.ControlModifier);
            tryCompare(child("settingsPage"), "opacity", 1);
        }

        function test_notWithoutSystemd() {
            start();
            openSettings();
            wait(200);
            verify(!question().visible && !setting().visible);
        }

        function test_notIfItIsOn() {
            Rig.putSystemd("enabled");
            start();
            tryCompare(LoginStart, "available", true);
            wait(100);
            verify(!question().visible);
            openSettings();
            verify(setting().visible);
            verify(child("startAtLogin").on);
        }

        function test_notWithoutACard() {
            Rig.putSystemd("disabled");
            Rig.startWithout("No RME card found.");
            tryCompare(Mixer, "connected", true);
            wait(100);
            compare(Rig.systemdCalls(), []);
            verify(!question().visible);
            start();
            tryCompare(question(), "visible", true);
            Rig.setPresent(false);
            tryCompare(question(), "visible", false);
        }

        // It takes nothing away and moves nothing.
        function test_place() {
            Rig.putSystemd("disabled", "[ $2 = show ] && sleep 0.3");
            start();
            const control = fader();
            control.forceActiveFocus(Qt.TabFocusReason);
            const before = control.mapToItem(null, 0, 0);
            verify(!question().visible);
            tryCompare(question(), "visible", true);
            waitForRendering(main.contentItem);
            verify(control.activeFocus);
            compare(control.mapToItem(null, 0, 0), before);
            const text = findChild(question(), "loginText");
            verify(text.text.startsWith("Start the mixer service at login?"));
            verify(text.text.includes("The mix is then restored without opening this window."));
            compare(child("loginYes").text, "Start at login");
            compare(child("loginNo").text, "Not now");
            // In a large window it covers the status bar and nothing else.
            const at = question().mapToItem(null, 0, 0);
            compare(at.y + question().height, main.height);
            verify(question().height <= 30);
            // What is below gets no clicks.
            mouseClick(question(), question().width - 5, 5);
            verify(control.activeFocus && question().visible);
            // Keys still go to the fader.
            const level = Rig.shown("/playback/3/send/1/level");
            keyClick(Qt.Key_Up);
            verify(Rig.shown("/playback/3/send/1/level") !== level);
        }

        function test_smallWindow() {
            main.canDraw = false; // the status bar has more to say, and is higher
            main.width = 640;
            main.height = 400;
            startAsking();
            const no = child("loginNo"), text = child("loginText");
            verify(no.mapToItem(null, 0, 0).x + no.width <= main.width);
            verify(!text.truncated && text.height >= text.implicitHeight);
            verify(question().height <= 60);
            verify(question().height >= child("statusBar").height);
        }

        function test_notDuringADrag() {
            Rig.putSystemd("disabled", "[ $2 = show ] && sleep 0.2");
            start();
            const control = fader();
            mousePress(control, 10, 50);
            tryCompare(LoginStart, "asking", true);
            mouseMove(control, 10, 40);
            wait(150);
            verify(!question().visible);
            mouseMove(control, 10, 30);
            mouseRelease(control, 10, 30);
            tryCompare(question(), "visible", true);
        }

        function test_yes() {
            startAsking();
            const control = fader();
            control.forceActiveFocus(Qt.TabFocusReason);
            mouseClick(child("loginYes"));
            tryCompare(question(), "visible", false);
            verify(control.activeFocus);
            compare(Rig.systemdChanges(), [enable]);
            openSettings();
            verify(child("startAtLogin").on);
        }

        function test_notNow() {
            startAsking();
            mouseClick(child("loginNo"));
            tryCompare(question(), "visible", false);
            tryCompare(LoginStart, "busy", false);
            compare(Rig.systemdChanges(), [disable]);
            verify(!child("startAtLogin").on);
            // Not again
            Rig.stop();
            tryCompare(main, "ready", false);
            start();
            LoginStart.refresh();
            wait(200);
            verify(!question().visible);
        }

        function test_keyboard() {
            startAsking();
            const yes = child("loginYes"), no = child("loginNo");
            verify(yes.Accessible.name !== "" && no.Accessible.name !== "");
            // It comes right before what is at the top.
            child("settings").forceActiveFocus(Qt.TabFocusReason);
            let steps = 0;
            while (!no.activeFocus && ++steps < 12)
                keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            verify(no.visualFocus);
            keyClick(Qt.Key_Tab, Qt.ShiftModifier);
            verify(yes.visualFocus);
            keyClick(Qt.Key_Return);
            tryCompare(question(), "visible", false);
            verify(mixer().activeFocus);
            compare(Rig.systemdChanges(), [enable]);
        }

        function test_escape_data() {
            return [{ tag: "in it", inside: true }, { tag: "in the mixer", inside: false }];
        }
        function test_escape(data) {
            startAsking();
            if (data.inside)
                child("loginYes").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Escape);
            tryCompare(question(), "visible", false);
            tryCompare(LoginStart, "busy", false);
            compare(Rig.systemdChanges(), [disable]);
            verify(mixer().activeFocus);
        }

        // Escape is for the page first.
        function test_escapeClosesTheSettingsFirst() {
            startAsking();
            openSettings();
            keyClick(Qt.Key_Escape);
            verify(!child("settingsPage").open);
            verify(LoginStart.asking);
            keyClick(Qt.Key_Escape);
            verify(!LoginStart.asking);
        }

        function test_failure() {
            Rig.putSystemd("disabled", "[ $2 = enable ] && echo 'Access denied' >&2 && exit 1");
            start();
            tryCompare(question(), "visible", true);
            mouseClick(child("loginYes"));
            const text = child("loginText");
            tryVerify(() => text.text.includes("Access denied"));
            verify(question().visible);
            verify(!child("startAtLogin").on);
            Rig.putSystemd("disabled");
            mouseClick(child("loginYes"));
            tryCompare(question(), "visible", false);
            verify(LoginStart.on);
        }

        // What is wrong with the mixer is more important, and is said in the same place.
        function test_warningsGoFirst() {
            Rig.setOtherMixer(true);
            Rig.putSystemd("disabled");
            start();
            Rig.setOtherMixer(false);
            tryCompare(LoginStart, "asking", true);
            verify(Mixer.warnings.length > 0);
            wait(100);
            verify(!question().visible);
            tryCompare(question(), "visible", true, 5000);
        }

        // --- The setting

        function test_setting() {
            Rig.putSystemd("enabled");
            start();
            tryCompare(LoginStart, "available", true);
            openSettings();
            const button = child("startAtLogin");
            verify(button.on && button.Accessible.name !== "");
            button.forceActiveFocus(Qt.TabFocusReason);
            waitForRendering(main.contentItem);
            tryVerify(() => {
                const y = button.mapToItem(child("settingsPage"), 0, 0).y;
                return y >= 0 && y + button.height <= child("settingsPage").height;
            });
            mouseClick(button);
            verify(!button.on);
            tryCompare(LoginStart, "busy", false);
            keyClick(Qt.Key_Space);
            verify(button.on);
            tryCompare(LoginStart, "busy", false);
            compare(Rig.systemdChanges(), [disable, enable]);
            // Changed elsewhere: it is read each time that the page opens.
            keyClick(Qt.Key_Escape);
            Rig.setUnitState("disabled");
            openSettings();
            tryCompare(button, "on", false);
        }

        function test_settingFails() {
            Rig.putSystemd("enabled", "[ $2 = disable ] && echo 'Access denied' >&2 && exit 1");
            start();
            tryCompare(LoginStart, "available", true);
            openSettings();
            const button = child("startAtLogin"), problem = child("loginProblem");
            verify(!problem.visible);
            button.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            verify(!button.on);
            tryCompare(button, "on", true);
            verify(problem.visible && problem.text.includes("Access denied"));
        }

        // The switch is an answer.
        function test_settingAnswersTheQuestion() {
            startAsking();
            openSettings();
            child("startAtLogin").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            tryCompare(question(), "visible", false);
            verify(child("startAtLogin").activeFocus);
            tryCompare(LoginStart, "busy", false);
            compare(Rig.systemdChanges(), [enable]);
        }
    }
}
