// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Offers to learn a knob or button for one control.
PopupMenu {
    id: root

    function show(where: Item, x: real, y: real, path: string, text: string, also = "") {
        learn.prepare([{ path: path, text: text, also: also }]);
        popup(where, x, y);
    }

    contentWidth: 226

    LearnEntries {
        id: learn
        menu: root
    }
}
