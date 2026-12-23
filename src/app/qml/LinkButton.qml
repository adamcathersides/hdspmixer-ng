// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Joins two neighbouring strips, or splits them again: two rings, which
// interlock when linked.
T.AbstractButton {
    id: root

    property bool linked: false
    property color accent: Theme.ink
    readonly property string tip: linked ? qsTr("Split into two channels") : qsTr("Link as a stereo pair")

    implicitWidth: 20
    implicitHeight: 17
    focusPolicy: Qt.StrongFocus
    onPressed: Tips.hide(root)
    onHoveredChanged: hovered ? Tips.show(root, tip) : Tips.hide(root)
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: linked
    Accessible.description: tip

    component Ring: Rectangle {
        y: (root.height - height) / 2
        width: 9
        height: 7
        radius: 3.5
        color: "transparent"
        border.width: 1.5
        border.color: root.linked ? root.accent : root.hovered || root.visualFocus ? Theme.ink : Theme.faint
        Behavior on x { NumberAnimation { duration: Theme.transition } }
    }

    background: Rectangle {
        radius: 4
        color: root.hovered ? Theme.popup : "transparent"

        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: Item {
        opacity: root.linked || root.hovered || root.visualFocus ? 1 : 0.7
        Ring { x: root.width / 2 - (root.linked ? 7 : 9.5) }
        Ring { x: root.width / 2 + (root.linked ? -2 : 0.5) }
    }
}
