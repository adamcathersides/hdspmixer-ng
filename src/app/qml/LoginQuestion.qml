// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Asks once whether systemd is to start the mixer service at login.
NoticeBar {
    id: root

    property bool ready: false // there is a mixer
    property bool shown: false
    // The status bar has something more important to say.
    readonly property bool urgent: Mixer.lastError !== "" || Mixer.warnings.length > 0
    readonly property bool due: LoginStart.asking && ready && !urgent

    function refuse() {
        if (visible)
            LoginStart.answer(false);
    }
    onReadyChanged: {
        if (!ready)
            leave();
        else if (!LoginStart.available)
            LoginStart.refresh();
    }

    // Comes and goes only while the user is not dragging anything.
    Timer {
        interval: 50
        repeat: true
        triggeredOnStart: true
        running: root.shown !== root.due
        onTriggered: {
            if (LoginStart.inHand(root.Window.window))
                return;
            if (!root.due)
                root.leave();
            root.shown = root.due;
        }
    }

    visible: shown && ready
    text: LoginStart.problem !== "" ? LoginStart.problem
        : qsTr("Start the mixer service at login?") + " " + qsTr("The mix is then restored without opening this window.")
    textName: "loginText"
    spacing: 6
    Keys.onEscapePressed: event => { if (!event.isAutoRepeat) refuse(); }

    actions: [
        NoticeAction {
            objectName: "loginYes"
            accent: root.accent
            opacity: LoginStart.busy ? 0.4 : 1
            text: qsTr("Start at login")
            onActivated: LoginStart.answer(true)
        },
        NoticeAction {
            objectName: "loginNo"
            accent: root.accent
            text: qsTr("Not now")
            onActivated: root.refuse()
        },
        Item { Layout.fillWidth: true }
    ]
}
