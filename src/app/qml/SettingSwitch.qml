// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A setting on a SidePage that is on or off: its text, and a switch at the right.
MasterSwitch {
    x: -10 // its text is in line with the others
    width: (parent?.width ?? 0) + 20
    plain: true
    onColor: "transparent"
    count: 1
    holdingColor: accent
    Accessible.name: text
}
