// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The title of a Column, and the box around all of it in themes that have such.
Label {
    id: root

    required property Item section

    width: Theme.bevel ? section.width : implicitWidth
    horizontalAlignment: Theme.bevel ? Text.AlignHCenter : Text.AlignLeft
    Accessible.role: Accessible.Heading
    Accessible.name: text

    Box {
        x: -10
        y: -7
        width: root.section.width + 20
        height: root.section.height + 17
    }
}
