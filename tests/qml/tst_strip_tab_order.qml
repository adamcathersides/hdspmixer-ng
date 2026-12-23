// SPDX-License-Identifier: GPL-2.0-or-later
// The way of Tab through the window and back. Slow, so on its own.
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

        // Through all rows and back again. The second is a window of 900 x 560.
        function test_tabGoesBackTheSameWay_data() {
            return [
                { tag: "narrow", height: 1000, pause: 1 },
                { tag: "narrow and short", height: 480, pause: 1 },
                { tag: "narrow and short, quickly", height: 480 },
                { tag: "narrow and short, slowly", height: 480, pause: 30 }
            ];
        }
        function test_tabGoesBackTheSameWay(data) {
            mixer.width = 900;
            mixer.height = data.height;
            wait(50);
            verify(mixer.maxScrollX > 0);
            compare(mixer.maxScrollY > 0, data.height < 1000);
            const name = item => {
                const place = mixer.placeOf(item);
                return item.objectName + (place ? " of " + place.row + ", " + place.channel : "");
            };
            const shown = item => {
                if (item.objectName !== "rowHeader")
                    return inView(item);
                const y = item.mapToItem(mixer, 0, 0).y; // it is beside the strips' view
                return Math.min(y + item.height, mixer.viewHeight) - Math.max(y, 0) >= item.height / 2;
            };
            const start = control(0, 0, "name");
            const walk = modifiers => {
                const way = [];
                start.forceActiveFocus(Qt.TabFocusReason);
                do {
                    if (data.pause) {
                        wait(data.pause);
                        verify(shown(mixer.focusItem), name(mixer.focusItem) + " is out of view after " + way.slice(-2).map(name));
                    }
                    way.push(mixer.focusItem);
                    keyClick(Qt.Key_Tab, modifiers);
                } while (mixer.focusItem !== start && way.length < 1000);
                return way;
            };
            const forth = walk(Qt.NoModifier), back = walk(Qt.ShiftModifier);
            // 7 controls on inputs and playbacks, 4 on outputs, links, headers
            compare(new Set(forth).size, forth.length);
            compare(forth.length, 26 * (6 + 6) + 26 * 4 + 3 * 13 + 3);
            compare(back.map(name).join("; "), [start].concat(forth.slice(1).reverse()).map(name).join("; "));
            verify(back.every((item, i) => item === forth[(forth.length - i) % forth.length]));
        }
    }
}
