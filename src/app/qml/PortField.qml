// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Nothing but digits; what is out of range is not taken.
EditableText {
    id: field
    property int port: 0
    signal chosen(port: int)
    text: port > 0 ? port : ""
    width: 64
    height: 28
    maximumLength: 5
    color: Theme.square ? Theme.levelInk : Theme.ink
    bold: true
    Accessible.role: Accessible.EditableText
    Accessible.description: text
    onPressed: edit()
    onCommitted: typed => {
        const trimmed = typed.trim();
        if (/^\d*$/.test(trimmed))
            chosen(Number(trimmed));
    }
    background: Rectangle {
        radius: Theme.corner(3)
        color: Theme.well
    }
}
