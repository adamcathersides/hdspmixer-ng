// SPDX-License-Identifier: GPL-2.0-or-later
// The help page, with and without a mixer.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    name: "Help"

    property var opened: []

    function page() { return child("helpPage"); }
    function shown(on) {
        tryCompare(page(), "opacity", on ? 1 : 0);
        waitForRendering(main.contentItem, 100);
    }
    function open() {
        opened = [];
        page().openAddress = address => { opened.push(address); return true; };
        keyClick(Qt.Key_F1);
        shown(true);
    }

    function test_openAndClose() {
        const fader = control(1, 2, "fader");
        fader.forceActiveFocus(Qt.TabFocusReason);
        open();
        verify(page().activeFocus);
        keyClick(Qt.Key_Escape);
        shown(false);
        verify(fader.activeFocus);
        const button = child("help");
        verify(button.Accessible.name !== "");
        mouseClick(button);
        shown(true);
        verify(button.on);
        mouseClick(child("closeHelp"));
        shown(false);
        keyClick(Qt.Key_F1);
        shown(true);
        keyClick(Qt.Key_F1);
        shown(false);
    }

    // They have the same place.
    function test_helpOrSettings() {
        const settings = child("settingsPage");
        open();
        keyClick(",", Qt.ControlModifier);
        verify(settings.open && !page().open && settings.activeFocus);
        keyClick(Qt.Key_F1);
        verify(!settings.open && page().open && page().activeFocus);
        shown(true);
        compare(page().mapToItem(main.contentItem, 0, 0), settings.mapToItem(main.contentItem, 0, 0));
        compare(page().height, settings.height);
        verify(mixer().covered > 0);
        keyClick(Qt.Key_Escape);
        shown(false);
        compare(mixer().covered, 0);
    }

    function test_version() {
        const before = Application.version;
        Application.version = "1.2.3";
        open();
        const text = child("version").text;
        Application.version = before;
        verify(text.includes("1.2.3"), text);
    }

    function test_links() {
        open();
        for (const name of ["documentation", "releases", "report"])
            mouseClick(child(name));
        compare(opened, ["https://adamcathersides.github.io/hdspmixer-ng/",
                         "https://github.com/adamcathersides/hdspmixer-ng/releases",
                         "https://github.com/adamcathersides/hdspmixer-ng/issues"]);
        verify(!child("unopened").visible);
        page().openAddress = () => false;
        mouseClick(child("documentation"));
        verify(child("unopened").visible && child("unopened").text.includes("https://adamcathersides"));
    }

    // Somebody whose card or service is not there needs it most.
    function test_withoutAMixer() {
        Rig.stop();
        tryCompare(main, "ready", false);
        verify(child("hint").text.includes("F1"));
        open();
        compare(page().mapToItem(main.contentItem, page().width, 0).x, main.width);
        mouseClick(child("documentation"));
        compare(opened.length, 1);
        keyClick(Qt.Key_Escape);
        shown(false);
    }

    function test_smallWindow() {
        main.width = main.minimumWidth;
        main.height = main.minimumHeight;
        waitForRendering(main.contentItem, 100);
        for (const name of ["help", "settings"]) {
            const button = child(name), x = button.mapToItem(main.contentItem, 0, 0).x;
            verify(x >= 0 && x + button.width <= main.width, name + " at " + x);
        }
        open();
        const version = child("documentation"), y = () => version.mapToItem(page(), 0, 0).y;
        const before = y();
        keyClick(Qt.Key_Down);
        verify(y() < before);
        for (let i = 0; i < 10; ++i)
            keyClick(Qt.Key_PageDown);
        const end = y();
        keyClick(Qt.Key_PageDown);
        compare(y(), end);
        for (let i = 0; i < 10; ++i)
            keyClick(Qt.Key_PageUp);
        compare(y(), before);
    }
}
