// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A button on a SidePage that does something.
ToggleButton {
    implicitHeight: 28
    strength: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.checkable: false
    Accessible.name: text
}
