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
    property bool ticks: false // a box to tick, in themes with raised edges
    property real strength: 1 // less for one that is of little use now
    readonly property bool ticked: ticks && Theme.bevel !== null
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

    opacity: Theme.bevel ? 1 : strength

    background: ButtonGround {
        raised: outlined
        outlined: !root.ticked && (root.on ? root.onColor.a > 0 : !root.plain)
        lit: root.on && root.onColor.hsvSaturation > 0.2
        ground: root.ticked ? "transparent" : root.on ? root.onColor : root.plain ? "transparent" : root.hovered ? Theme.hovered : Theme.raised

        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: Label {
        id: label
        text: root.text
        leftPadding: root.ticked ? 23 : 0
        horizontalAlignment: root.ticked ? Text.AlignLeft : Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.weight: root.ticked ? Font.Medium : Theme.strongWeight
        font.pixelSize: root.ticked ? Theme.fontSize : Theme.controlFontSize
        opacity: Theme.bevel ? root.strength : 1
        color: root.on && !root.ticked ? root.onTextColor : root.hovered ? Theme.ink : Theme.dim
        Loader {
            active: root.ticked
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: TickBox { on: root.on }
        }
    }
}
