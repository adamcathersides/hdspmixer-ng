// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A part of the control panel: a title and what is under it.
Column {
    id: root

    property string title
    property color accent: Theme.ink

    width: parent?.width ?? 0
    spacing: 8

    Label {
        width: root.width
        text: root.title
        font.pixelSize: Theme.sectionFontSize
        color: Theme.faint
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
}
