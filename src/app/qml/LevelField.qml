// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A level in dB. Click to type another one.
EditableText {
    id: root

    property real level: 0
    property real maxLevel: 2
    signal edited(real level)

    text: Levels.text(level)
    color: level > 0 ? Theme.ink : Theme.faint
    maximumLength: 12
    onPressed: edit()
    onCommitted: typed => {
        // As it was shown, so nothing was typed. The level may have more digits.
        if (typed === text)
            return;
        const parsed = Levels.parse(typed, maxLevel);
        if (!isNaN(parsed))
            edited(parsed);
    }
}
