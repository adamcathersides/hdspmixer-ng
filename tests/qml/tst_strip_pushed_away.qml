// SPDX-License-Identifier: GPL-2.0-or-later
// No keys for what went out of view without scrolling. Slow, so on its own.
import QtQuick
import QtTest
import Hdspmixer
import Rig

Item {
    width: 1700
    height: 1000

    MixerView {
        id: view
        width: 1700
        height: 1000
    }

    StripCase {
        mixer: view

        // Out of view without any scrolling.
        function test_noKeysForWhatIsPushedAway_data() {
            const unfold = () => { mixer.toggleRow(0); mixer.toggleRow(1); };
            return [
                { tag: "rows unfold", height: 480, folded: true, row: 2, channel: 0, act: unfold },
                { tag: "rows unfold, by keyboard", height: 480, folded: true, row: 2, channel: 0, act: unfold, keyboard: true },
                { tag: "shorter", row: 2, channel: 0, act: () => mixer.height = 400 },
                { tag: "shorter, partly", row: 2, channel: 0, act: () => mixer.height = 514 },
                { tag: "narrower", row: 1, channel: 20, act: () => mixer.width = 700 },
                { tag: "narrower, partly", row: 1, channel: 9, act: () => mixer.width = 590 }
            ];
        }
        function test_noKeysForWhatIsPushedAway(data) {
            for (const pause of [0, 20, 300]) {
                mixer.height = data.height ?? 1000;
                mixer.width = 1700;
                mixer.scrollX = mixer.scrollY = 0;
                mixer.rows[0].expanded = mixer.rows[1].expanded = !data.folded;
                wait(300);
                const fader = control(data.row, data.channel, "fader");
                const path = strip(data.row, data.channel).levelPath;
                Mixer.set(path, 0.5);
                if (data.keyboard)
                    fader.forceActiveFocus(Qt.TabFocusReason);
                else
                    mouseClick(fader);
                wait(50);
                verify(inView(fader) && fader.activeFocus);
                data.act();
                for (let i = 0; i < 12; ++i) {
                    wait(pause);
                    const visible = inView(fader), before = fader.position;
                    keyClick(Qt.Key_PageDown);
                    if (!visible)
                        compare(fader.position, before);
                }
                wait(300);
                verify(!inView(fader));
                const before = levels();
                keyClick(Qt.Key_PageDown);
                keyClick(Qt.Key_Home);
                compare(levels(), before);
            }
        }
    }
}
