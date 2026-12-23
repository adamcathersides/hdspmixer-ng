// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// On while it is held: with the pointer, a finger or Space. A finger that slips off
// still holds it.
T.AbstractButton {
    id: root

    required property Talkback talkback
    property color accent: Theme.ink
    readonly property bool on: Mixer.talkback
    readonly property bool heard: Mixer.phonesPairs.some(pair => pair >= 0) // or it only dims Main

    implicitHeight: Theme.talkHeight
    focusPolicy: Qt.StrongFocus
    text: qsTr("Talk")
    onHoveredChanged: hovered && !on ? Tips.show(root, heard ? qsTr("Hold to talk to the phones (T)")
        : qsTr("Right-click an output and choose Phones 1 to 4. Until then, Talk only dims Main.")) : Tips.hide(root)
    Accessible.name: qsTr("Talk to the phones while held")
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.description: heard ? "" : hint.text

    onVisibleChanged: if (!visible) talkback.end()
    onEnabledChanged: if (!enabled) talkback.end()

    // The button is not pressed by a click that only closes a menu, but it lets go when
    // the finger slips off. The handler is the other way round.
    onPressed: {
        Tips.hide(root);
        if (finger.active) // or nothing would end it
            talkback.begin();
    }
    PointHandler {
        id: finger
        acceptedButtons: Qt.LeftButton
        onActiveChanged: if (!active) root.talkback.end()
    }
    Keys.onPressed: event => {
        if (event.key !== Qt.Key_Space)
            return;
        event.accepted = true;
        if (event.isAutoRepeat)
            return;
        space.letGo();
        space.hold();
        if (space.held)
            root.talkback.begin();
    }
    HeldKey {
        id: space
        window: root.Window.window
        onHeldChanged: if (!held) root.talkback.end()
    }
    // From now on, Space is for another control.
    onActiveFocusChanged: if (!activeFocus) space.letGo()

    background: Rectangle {
        radius: Theme.buttonRadius
        color: root.on ? Theme.talk : root.hovered ? Theme.raisedHot : Theme.raised
        // At once when it goes on
        Behavior on color {
            enabled: !root.on
            ColorAnimation { duration: Theme.transition }
        }

        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: Item {
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.heard ? Math.round((parent.height - height) / 2) : 6
            text: root.text
            font.weight: Font.DemiBold
            font.pixelSize: Theme.largeFontSize
            color: root.on ? Theme.talkInk : root.hovered ? Theme.ink : Theme.dim
        }
        Label {
            id: hint
            objectName: "talkHint"
            y: 25
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            visible: !root.heard
            text: qsTr("Set phones to talk to")
            font.pixelSize: Theme.noteFontSize
            color: root.on ? Theme.talkInk : Theme.dim
        }
    }
}
