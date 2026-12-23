// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

T.ScrollBar {
    id: root

    padding: 2
    minimumSize: 0.05
    implicitWidth: 10
    implicitHeight: 10
    policy: T.ScrollBar.AlwaysOn
    visible: size < 1
    contentItem: Rectangle {
        radius: 3
        color: root.pressed || root.hovered ? Theme.dim : Theme.scrollBar
        Behavior on color { ColorAnimation { duration: Theme.transition } }
    }
}
