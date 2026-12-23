// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// The line at the bottom: the card, what is wrong or else what one can do, and a
// way to take over what the card plays. That asks first, in the same place.
Rectangle {
    id: root

    property bool ready: false
    property color accent: Theme.ink
    property list<string> hints
    property string notice // less than a warning, more than a hint
    property string readout // of the matrix
    property bool asking: false

    // For one mixer; a question about another must not be answered by accident.
    onReadyChanged: asking = false
    Connections {
        target: Mixer.outputs
        function onCountChanged() { root.asking = false; }
    }
    function ask(show: bool) {
        const reason = (show ? read : yes.activeFocus ? yes : no).focusReason;
        const focused = show ? read.activeFocus : yes.activeFocus || no.activeFocus;
        asking = show;
        if (focused) // the other button has gone
            (show ? no : read).forceActiveFocus(reason);
    }

    implicitHeight: Math.max(30, Math.ceil((asking ? question : hint).implicitHeight) + 12)
    color: Theme.well

    component Action: ToggleButton {
        implicitHeight: 22
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.checkable: false
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 10
        spacing: 20

        Row {
            spacing: 7
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8
                height: 8
                radius: 4
                color: root.ready ? Theme.ready : Mixer.connected || Launcher.starting ? Theme.warning : Theme.error
            }
            Label {
                objectName: "status"
                readonly property string rate: ({
                    "single": qsTr("32\u201348 kHz"), "double": qsTr("64\u201396 kHz"), "quad": qsTr("128\u2013192 kHz")
                })[Mixer.sampleSpeed] ?? ""
                text: !Mixer.connected ? (Launcher.starting ? qsTr("Starting") : qsTr("Not connected"))
                    : !Mixer.cardPresent ? qsTr("No card")
                    : rate === "" ? Mixer.cardName : Mixer.cardName + ", " + rate
            }
        }

        Label {
            id: hint
            objectName: "hint"
            readonly property bool warns: Mixer.warnings.length > 0 && root.ready
            readonly property bool urgent: Mixer.lastError !== "" || warns || root.ready && root.notice !== ""
            Layout.fillWidth: true
            visible: !root.asking
            wrapMode: urgent ? Text.Wrap : Text.NoWrap
            maximumLineCount: urgent ? 2 : 1
            elide: Text.ElideRight
            color: Mixer.lastError !== "" ? Theme.error : warns ? Theme.warning : Theme.dim
            // Without a mixer, the message in the middle of the window says the rest.
            text: Mixer.lastError !== "" ? Mixer.lastError
                : warns ? Mixer.warnings.join("   ")
                : !root.ready ? ""
                : root.notice !== "" ? root.notice : root.hints.join("      ")

            HoverHandler {
                onHoveredChanged: hovered && hint.urgent ? Tips.show(hint, hint.text) : Tips.hide(hint)
            }
        }
        Label {
            objectName: "readout"
            Layout.maximumWidth: root.width * 0.4
            visible: !root.asking && root.readout !== "" && root.ready
            elide: Text.ElideMiddle
            font.weight: Font.DemiBold
            text: root.readout
        }
        Action {
            id: read
            objectName: "readCard"
            visible: root.ready && !root.asking
            text: qsTr("Read from card")
            tip: qsTr("Take over what the card plays now, for example after another program has changed it")
            onActivated: root.ask(true)
        }

        Label {
            id: question
            objectName: "question"
            Layout.fillWidth: true
            visible: root.asking
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignRight
            // The card knows only what is audible.
            readonly property bool silencing: Mixer.muteMaster && Mixer.muteCount > 0 || Mixer.soloMaster && Mixer.soloCount > 0
            text: qsTr("Replace all mixes with what the card plays now? The sound stays the same.")
                + (silencing ? " " + qsTr("Channels silenced by a mute or solo will be off.") : "")
        }
        // The second click of a double-click lands on Cancel, which is where the button was.
        RowLayout {
            visible: root.asking
            spacing: 6
            Keys.onEscapePressed: root.ask(false)

            Action {
                id: yes
                objectName: "readYes"
                text: qsTr("Replace")
                on: true
                onActivated: {
                    root.ask(false);
                    Mixer.readFromCard();
                }
            }
            Action {
                id: no
                objectName: "readNo"
                Layout.preferredWidth: read.implicitWidth
                text: qsTr("Cancel")
                on: true
                onActivated: root.ask(false)
            }
        }
    }
}
