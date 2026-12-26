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
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: linked
    Accessible.description: tip

    background: Rectangle {
        radius: 4
        color: root.hovered ? Theme.popup : "transparent"

        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: LinkRings {
        opacity: root.linked || root.hovered || root.visualFocus ? 1 : 0.7
        linked: root.linked
        color: root.linked ? (Theme.plate ? Theme.ink : root.accent) : root.hovered || root.visualFocus ? Theme.ink : Theme.faint
    }
}
