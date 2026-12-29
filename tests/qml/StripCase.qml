// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests of the strips share. The file that uses it shows the MixerView.
import QtQuick
import QtTest
import Hdspmixer
import Rig

TestCase {
    required property MixerView mixer
    property string theme: "dark"

    name: "MixerView"
    when: windowShown

    function init() {
        failOnWarning(/.?/);
        Look.theme = theme;
        mixer.width = 1700;
        mixer.height = 1000;
        mixer.scrollX = mixer.scrollY = 0;
        Rig.start();
        tryCompare(Mixer, "connected", true);
        awaitStrips(26);
        Mixer.selectedPair = 0;
        Mixer.perStrip = false;
        for (const row of mixer.rows)
            row.expanded = true;
        wait(250); // for rows to unfold
    }
    function cleanup() {
        Rig.stop();
        tryCompare(Mixer, "connected", false);
    }

    function pair(row, index) { return mixer.rows[row].list.itemAtIndex(index); }
    function strip(row, channel) {
        const p = pair(row, channel >> 1);
        return p ? p.stripOf(channel & 1) : null;
    }
    // The lists build them bit by bit, and Tab could get into one that is not finished.
    function awaitStrips(count) {
        for (let row = 0; row < 3; ++row)
            for (let channel = 0; channel < count; channel += 2)
                tryVerify(() => strip(row, channel) !== null);
    }
    function control(row, channel, name) { return findChild(strip(row, channel), name); }
    function drag(item, dy) {
        mousePress(item, item.width / 2, item.height / 2);
        mouseMove(item, item.width / 2, item.height / 2 + dy);
        mouseRelease(item, item.width / 2, item.height / 2 + dy);
    }
    function near(actual, expected, margin = 1e-6) {
        verify(Math.abs(actual - expected) < margin, actual + " is not " + expected);
    }

    function focused(row, channel, name) {
        const item = control(row, channel, name);
        verify(item.visualFocus, name + " of " + row + ", " + channel);
        return item;
    }

    // Every send of every mix and all output levels, as shown.
    function levels() {
        const all = [];
        for (let row = 0; row < 2; ++row)
            for (let ch = 0; ch < mixer.rows[row].model.count; ++ch)
                for (let out = 0; out < Mixer.outputs.count; ++out)
                    all.push(Mixer.cell(row, ch, out).toFixed(6));
        for (let ch = 1; ch <= Mixer.outputs.count; ++ch)
            all.push(Rig.value("/output/" + ch + "/level").toFixed(6));
        return all.join(" ");
    }
    function type(text) {
        for (const c of text)
            keyClick(c);
    }
    function center(item) { return item.mapToItem(mixer, item.width / 2, item.height / 2); }
    // On the view, not on a control: controls move away under the pointer.
    function pressAt(p) { mousePress(mixer, p.x, p.y); }
    function moveTo(p, dx, dy) { mouseMove(mixer, p.x + dx, p.y + dy); }
    function releaseAt(p, dx, dy) { mouseRelease(mixer, p.x + dx, p.y + dy); }

    // Whether at least half of it can be seen.
    function inView(item) {
        const p = item.mapToItem(mixer, 0, 0), right = mixer.labelWidth + mixer.viewWidth;
        const w = Math.min(p.x + item.width, right) - Math.max(p.x, mixer.labelWidth);
        const h = Math.min(p.y + item.height, mixer.viewHeight) - Math.max(p.y, 0);
        return w >= item.width / 2 && h >= item.height / 2;
    }
}
