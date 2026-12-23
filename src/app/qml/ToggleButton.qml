// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// A switch that acts when pressed, not when released. It shows on, and leaves it
// to the owner to change that.
T.AbstractButton {
    id: root

    property bool on: false
    property color onColor: Theme.chosen
    property color onTextColor: Theme.chosenInk
    property color accent: Theme.ink
    property string tip
    property bool plain: false // no ground of its own while it is off
    signal activated

    implicitWidth: label.implicitWidth + 20
    implicitHeight: 21
    hoverEnabled: true // some platforms have it off
    focusPolicy: Qt.StrongFocus
    onPressed: {
        Tips.hide(root);
        activated();
    }
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) activated(); }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) activated(); }
    onHoveredChanged: hovered ? Tips.show(root, tip) : Tips.hide(root)

    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: activated()
    Accessible.onToggleAction: activated()

    background: Rectangle {
        radius: Theme.buttonRadius
        border.color: Theme.buttonLine
        border.width: Theme.buttonLine.a > 0 && (root.on ? root.onColor.a > 0 : !root.plain) ? 1 : 0
        color: root.on ? root.onColor : root.plain ? "transparent" : root.hovered ? Theme.hovered : Theme.raised
        Behavior on color { ColorAnimation { duration: Theme.transition } }

        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: Label {
        id: label
        text: root.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.weight: Font.DemiBold
        color: root.on ? root.onTextColor : root.hovered ? Theme.ink : Theme.dim
    }
}
