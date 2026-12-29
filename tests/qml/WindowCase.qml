// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests of the whole window share: a new one for each test function.
import QtQuick
import QtTest
import Hdspmixer
import Rig

TestCase {
    id: root

    property Main main: null
    readonly property Component mainComponent: Component {
        Main {
            canDraw: true
            panelFoldsBelow: 100 // the tests' screen is small
        }
    }

    when: windowShown

    function init() {
        Platform.ignoreSizeHints();
        failOnWarning(/.?/);
        main = createTemporaryObject(mainComponent, null);
        main.width = 1300;
        main.height = 800;
        main.requestActivate();
        tryCompare(main, "active", true);
        Rig.start();
        tryCompare(main, "ready", true);
        mixer().forceActiveFocus();
        waitForRendering(main.contentItem);
    }
    function cleanup() {
        Rig.stop();
        tryCompare(Mixer, "connected", false);
        Mixer.selectedPair = 0;
        Mixer.hiddenStrips = [];
    }

    function child(name) { return findChild(main.contentItem, name); }
    function mixer() { return child("mixer"); }
    function pair(row, index) { return mixer().rows[row].list.itemAtIndex(index); }
    function strip(row, channel) { return pair(row, channel >> 1).stripOf(channel & 1); }
    function control(row, channel, name) { return findChild(strip(row, channel), name); }
    function near(actual, expected) {
        verify(Math.abs(actual - expected) < 1e-3, actual + " is not " + expected);
    }
    function type(text) {
        for (const c of text)
            keyClick(c);
    }

    function entries(menu) {
        const all = [];
        for (let i = 0; i < menu.count; ++i)
            if (menu.itemAt(i).visible && menu.itemAt(i).text)
                all.push(menu.itemAt(i));
        return all;
    }
    function texts(menu) { return entries(menu).map(entry => entry.text).join(); }
    function entry(menu, text) { return entries(menu).find(entry => entry.text === text); }
    function choose(menu, text) {
        tryCompare(menu, "opened", true);
        waitForRendering(main.contentItem, 100);
        mouseClick(entry(menu, text));
        tryCompare(menu, "visible", false);
        wait(250); // no double-click with the next
    }
}
