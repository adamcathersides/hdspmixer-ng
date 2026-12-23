// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Lets a right-click, or the menu key, on a control offer to learn a knob or button for
// it. It covers the control and lets everything else through, so a right-click does
// nothing to that.
MouseArea {
    id: root

    required property string path // see MixerClient::learn
    property string what: qsTr("Learn MIDI")
    property Item control: parent // has the focus for the menu key
    readonly property alias menu: loader.item

    function open(x: real, y: real) {
        Tips.hideAny();
        loader.active = true;
        (loader.item as LearnMenu).show(root, x, y, path, what);
    }
    function close() {
        (loader.item as LearnMenu)?.close();
    }

    anchors.fill: parent
    acceptedButtons: Qt.RightButton
    onPressed: event => open(event.x, event.y)
    onVisibleChanged: if (!visible) close()
    onEnabledChanged: if (!enabled) close()

    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        autoRepeat: false
        enabled: root.enabled && root.control.activeFocus
        onActivated: root.open(root.width / 2, root.height)
    }

    Loader {
        id: loader
        active: false
        sourceComponent: LearnMenu {
            onUsed: (entry, x, y) => guard.cover(entry.mapToItem(null, x, y))
        }
    }
    // The second click of a double-click in the menu must not hit what is under it, as
    // in MixerView.
    MouseArea {
        id: guard
        readonly property int reach: Application.styleHints.mouseDoubleClickDistance
        parent: guarding.running ? root.Window.contentItem : root
        z: 10
        width: 2 * reach + 1
        height: width
        visible: guarding.running
        function cover(at: point) {
            x = Math.round(at.x) - reach;
            y = Math.round(at.y) - reach;
            guarding.restart();
        }
        Timer {
            id: guarding
            interval: Application.styleHints.mouseDoubleClickInterval
        }
    }
}
