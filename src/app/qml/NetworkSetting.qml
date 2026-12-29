// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// A part of the settings page about remote control over the network: whether, and on which
// network and port. Off until the user has said on which network.
PagePart {
    id: root
    objectName: key + "Setting"

    required property string key // the names of its items start with it
    required property NetworkModel network
    property bool open: false // the page
    property color accent: Theme.ink
    property bool choosing: false // the network
    readonly property bool shown: network.on || choosing
    readonly property bool running: network.on && !choosing
    property alias switchText: power.text
    property string offText
    property string onText
    property string listeningText
    property string hint // what to do if nothing happens
    property string portTip

    signal unfolded // there is more to see now

    function choose() {
        network.refresh();
        choosing = true;
        unfolded();
    }
    // What had the focus is about to go.
    function focusSwitch() {
        power.forceActiveFocus(Qt.TabFocusReason);
    }

    onOpenChanged: {
        choosing = false;
        if (open)
            network.refresh();
    }
    Keys.onEscapePressed: event => {
        event.accepted = choosing;
        if (!choosing)
            return;
        focusSwitch();
        choosing = false;
    }

    // On a dark ground: on the page, some themes' red is hard to read.
    component Problem: Rectangle {
        property alias text: words.text
        width: parent?.width ?? 0
        height: words.height + 12
        radius: Theme.corner(4)
        color: Theme.well
        visible: text !== ""
        Label {
            id: words
            x: 8
            y: 6
            width: parent.width - 16
            wrapMode: Text.Wrap
            color: Theme.error
        }
    }

    Column {
        width: parent.width
        spacing: 4

        SettingSwitch {
            id: power
            accent: root.accent
            objectName: root.key + "On"
            on: root.shown
            tip: qsTr("A network must be selected first")
            onActivated: {
                if (root.network.on)
                    root.network.turnOff();
                else if (!root.choosing)
                    return root.choose();
                root.choosing = false;
            }
        }
        Note {
            text: root.shown ? root.onText : root.offText
            color: root.shown ? Theme.ink : Theme.dim
        }
        Problem {
            objectName: root.key + "Problem"
            // Also one about the file, whatever the state
            text: root.network.state === "waiting" && root.network.on ? "" : root.network.problem
        }
    }

    // --- Which network

    Column {
        objectName: root.key + "Choices"
        width: parent.width
        spacing: 4
        visible: root.choosing

        Heading { text: qsTr("Select a network") }
        Repeater {
            model: root.network.choices
            ToggleButton {
                required property var modelData
                required property int index
                objectName: root.key + "Choice" + index
                width: root.width
                implicitHeight: 28
                accent: root.accent
                on: modelData.chosen
                text: modelData.loopback ? qsTr("This computer only") : qsTr("%1 (%2)").arg(modelData.address).arg(modelData.interface)
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                onActivated: {
                    const network = root.network, choice = modelData; // this button goes
                    root.focusSwitch();
                    root.choosing = false;
                    network.listenOn(choice.interface, choice.network);
                    root.unfolded();
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 6
        visible: root.running

        Note {
            objectName: root.key + "State"
            color: Theme.ink
            text: root.network.state === "listening" ? root.listeningText : root.network.state === "waiting" ? root.network.problem : ""
        }
        Note {
            objectName: root.key + "Hint"
            text: root.network.state === "listening" ? root.hint : ""
        }
        Row {
            spacing: 6
            PageAction {
                accent: root.accent
                objectName: root.key + "OtherNetwork"
                text: qsTr("Change network")
                tip: qsTr("Select a different network")
                onActivated: {
                    root.focusSwitch();
                    root.choose();
                }
            }
            Label {
                height: 28
                leftPadding: 10
                verticalAlignment: Text.AlignVCenter
                color: Theme.dim
                text: qsTr("Port")
            }
            PortField {
                accent: root.accent
                objectName: root.key + "Port"
                port: root.network.port
                tip: root.portTip
                Accessible.name: qsTr("Port")
                onChosen: port => root.network.setPort(port)
            }
        }
    }
}
