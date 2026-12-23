// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// Talkback is on while something is held. It opens a microphone to people's
// headphones, so whatever may mean that nobody holds it any more ends it, and then
// only a new press starts it again.
Item {
    id: root

    property bool held: false
    readonly property bool possible: enabled && Mixer.connected && Mixer.mainPair >= 0 && Mixer.talkInput >= 0
        && !T.Overlay.overlay?.visible // a menu
        && Window.visibility !== Window.Hidden && Window.visibility !== Window.Minimized
    readonly property bool windowActive: Window.active

    function begin() {
        if (held || !possible)
            return;
        held = true;
        Mixer.set("/talkback/on", 1);
    }
    function end() {
        if (!held)
            return;
        held = false;
        key.letGo();
        Mixer.set("/talkback/on", 0);
    }

    onPossibleChanged: if (!possible) end()
    // The press that activates the window may come before that does.
    onWindowActiveChanged: if (!windowActive) end()
    Component.onDestruction: end()
    Connections {
        target: Mixer
        // The service has ended it.
        function onTalkbackChanged() {
            if (!Mixer.talkback)
                root.held = false;
        }
    }

    Shortcut {
        sequence: "T"
        autoRepeat: false
        enabled: root.possible
        onActivated: {
            key.letGo(); // if the service has ended the last one
            key.hold();
            if (key.held)
                root.begin();
        }
    }
    HeldKey {
        id: key
        window: root.Window.window
        onHeldChanged: if (!held) root.end()
    }
}
