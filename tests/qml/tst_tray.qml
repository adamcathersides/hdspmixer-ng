// SPDX-License-Identifier: GPL-2.0-or-later
// The window and the system tray, with a tray of our own.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Tray"

    QtObject {
        id: host
        property bool available: true
        property bool shown: false
        property string title
        property var entries: []
        signal activated
        signal chosen(string name)
        function entry(name: string): var { return entries.find(e => e.name === name); }
    }

    function tray() {
        main.tray = host;
        Look.trayIcon = true;
        verify(main.inTray && host.shown && host.title === main.title);
    }
    function cleanup() {
        Look.trayIcon = false;
        host.available = true;
        Rig.stop();
        tryCompare(Mixer, "connected", false);
    }

    function test_closeHides() {
        tray();
        main.close();
        verify(!main.visible && main.hidden && !Mixer.metersWanted);
        main.wake();
        tryCompare(main, "active", true);
        verify(main.visible && !main.hidden && Mixer.metersWanted);
        compare(main.width, 1300);
        compare(main.height, 800);
    }
    function test_closeWithout() {
        main.close();
        verify(!main.visible && !main.hidden && !main.inTray);
    }
    function test_toggle() {
        tray();
        host.activated();
        verify(!main.visible);
        host.activated();
        tryCompare(main, "active", true);
        main.showMinimized();
        tryCompare(main, "shown", false);
        main.toggleShown();
        tryCompare(main, "shown", true);
    }
    function test_comesBackAsItWas() {
        tray();
        main.setFullscreen(true);
        tryCompare(main, "fullscreen", true);
        main.sleep();
        main.wake();
        tryCompare(main, "fullscreen", true);
        main.setFullscreen(false);
        main.showMaximized();
        tryCompare(main, "visibility", Window.Maximized);
        main.sleep();
        main.wake();
        tryCompare(main, "visibility", Window.Maximized);
    }
    function test_trayGone() {
        tray();
        main.sleep();
        host.available = false;
        tryCompare(main, "visible", true);
        main.close();
        verify(!main.visible && !main.hidden);
    }
    function test_menu() {
        tray();
        compare(host.entry("show").text, qsTr("Hide mixer"));
        host.chosen("show");
        verify(!main.visible);
        compare(host.entry("show").text, qsTr("Show mixer"));
        host.chosen("mini"); // by itself
        verify(!main.visible && main.mini && host.entry("mini").checked);
        host.chosen("mini");
        tryCompare(main, "mini", false);
        verify(!main.visible && !host.entry("mini").checked);
        Rig.setPresent(false);
        tryVerify(() => !host.entry("settings").enabled);
        Rig.setPresent(true);
        tryVerify(() => host.entry("settings").enabled);
    }
    function test_settings() {
        tray();
        main.sleep();
        host.chosen("settings");
        verify(main.visible && child("settingsPage").open);
        main.showPage("settings");
        verify(child("settingsPage").open);
    }
    function test_switch() {
        host.available = false;
        main.tray = host;
        child("settingsPage").toggle();
        tryCompare(child("settingsPage"), "opacity", 1);
        const button = child("trayIcon"), problem = child("trayProblem");
        verify(!button.enabled && problem.visible);
        host.available = true;
        verify(button.enabled && !problem.visible);
        button.activated();
        verify(Look.trayIcon && main.inTray);
        button.activated();
        verify(!main.inTray && !host.shown);
    }
}
