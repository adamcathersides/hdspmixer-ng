// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Shows where the keyboard is. Not shown for a focus that the mouse gave.
Rectangle {
    property color accent: Theme.ink

    anchors.fill: parent
    anchors.margins: -2
    color: "transparent"
    border.color: accent
    border.width: 2
    radius: Theme.focusRadius
}
