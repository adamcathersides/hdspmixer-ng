// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A level in dB. Click to type another one.
EditableText {
    id: root

    property real level: 0
    property real maxLevel: 2
    property color offInk: Theme.levelOff
    signal edited(real level)

    text: Levels.text(level)
    color: level > 0 ? Theme.levelInk : offInk
    textSize: Theme.controlFontSize
    maximumLength: 12
    onPressed: edit()
    onCommitted: typed => {
        const parsed = Levels.parse(typed, maxLevel);
        if (!isNaN(parsed))
            edited(parsed);
    }
    background: Rectangle {
        radius: Theme.corner(2)
        color: Theme.levelGround
        visible: color.a > 0
    }
}
