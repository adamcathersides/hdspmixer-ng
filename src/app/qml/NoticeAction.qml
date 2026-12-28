// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A button on a NoticeBar.
ToggleButton {
    implicitHeight: 22
    on: !Theme.bevel
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.checkable: false
}
