// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A small light in one colour.
Rectangle {
    property int size: 8

    implicitWidth: size
    implicitHeight: size
    radius: Theme.corner(size / 2)
    border.color: Theme.buttonLine
    border.width: Theme.bevel ? 1 : 0
}
