// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Asks once whether systemd is to start the mixer service at login. It lies over
// the status bar, so that nothing moves when it comes and goes, and takes no focus.
FocusScope {
    id: root

    property bool ready: false // there is a mixer
    property color accent: Theme.ink
    property Item view: null // what has the focus afterwards, if this had it
    property bool shown: false
    // The status bar has something more important to say.
    readonly property bool urgent: Mixer.lastError !== "" || Mixer.warnings.length > 0
    readonly property bool due: LoginStart.asking && ready && !urgent

    function refuse() {
        if (visible)
            LoginStart.answer(false);
    }
    function leave() {
        if (focus)
            view?.forceActiveFocus(Qt.OtherFocusReason);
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
    implicitHeight: Math.max(30, Math.ceil(words.implicitHeight) + 12)
    Keys.onEscapePressed: event => { if (!event.isAutoRepeat) refuse(); }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text

    component Action: ToggleButton {
        implicitHeight: 22
        on: !Theme.bevel
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.checkable: false
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bevel ? Theme.statusBar : Theme.strip
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    // Nothing gets through to what is below.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: {}
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 6

        Label {
            id: words
            objectName: "loginText"
            Layout.fillWidth: true
            Layout.maximumWidth: Math.ceil(implicitWidth)
            Layout.rightMargin: 14
            wrapMode: Text.Wrap
            text: LoginStart.problem !== "" ? LoginStart.problem
                : qsTr("Start the mixer service at login?") + " " + qsTr("The mix is then restored without opening this window.")
        }
        Action {
            objectName: "loginYes"
            opacity: LoginStart.busy ? 0.4 : 1
            text: qsTr("Start at login")
            onActivated: LoginStart.answer(true)
        }
        Action {
            objectName: "loginNo"
            text: qsTr("Not now")
            onActivated: root.refuse()
        }
        Item { Layout.fillWidth: true }
    }
}
