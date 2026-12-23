// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A raised edge from side to side, in themes that have such.
Rectangle {
    height: 1
    color: Theme.bevel?.boxLine ?? "transparent"
    visible: Theme.bevel !== null

    Rectangle {
        y: 1
        width: parent.width
        height: 1
        color: Theme.bevel?.boxLight ?? "transparent"
    }
}
