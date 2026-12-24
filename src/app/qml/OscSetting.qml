// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The part of the settings page about remote control over the network. Off until the
// user has said on which network.
Column {
    id: root
    objectName: "oscSetting"

    property bool open: false // the page
    property color accent: Theme.ink
    property bool choosing: false // the network
    readonly property OscModel osc: Mixer.osc
    readonly property bool shown: osc.on || choosing

    signal unfolded // there is more to see now

    function choose() {
        osc.refresh();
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
            osc.refresh();
    }
    Keys.onEscapePressed: event => {
        event.accepted = choosing;
        if (!choosing)
            return;
        focusSwitch();
        choosing = false;
    }
    spacing: 12

    component Note: Label {
        width: parent?.width ?? 0
        wrapMode: Text.Wrap
        color: Theme.dim
        visible: text !== ""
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
    component Heading: Label {
        color: Theme.dim
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Action: ToggleButton {
        implicitHeight: 28
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.checkable: false
        Accessible.name: text
    }
    component Radio: ToggleButton {
        implicitHeight: 28
        accent: root.accent
        Accessible.role: Accessible.RadioButton
    }
    component Tick: MasterSwitch {
        x: -10 // its text is in line with the others
        width: root.width + 20
        plain: true
        onColor: "transparent"
        accent: root.accent
        count: 1
        holdingColor: root.accent
        Accessible.name: text
    }
    // Nothing but digits; what is out of range is not taken.
    component PortField: EditableText {
        id: field
        property int port: 0
        signal chosen(port: int)
        text: port > 0 ? port : ""
        width: 64
        height: 28
        maximumLength: 5
        color: Theme.square ? Theme.levelInk : Theme.ink
        bold: true
        accent: root.accent
        Accessible.role: Accessible.EditableText
        Accessible.description: text
        onPressed: edit()
        onCommitted: typed => {
            const trimmed = typed.trim();
            if (/^\d*$/.test(trimmed))
                chosen(Number(trimmed));
        }
        background: Rectangle {
            radius: Theme.corner(3)
            color: Theme.well
        }
    }

    SectionTitle {
        section: root
        font.pixelSize: Theme.largeFontSize
        font.weight: Font.DemiBold
        text: qsTr("Remote control (OSC)")
    }
    Column {
        width: parent.width
        spacing: 4

        Tick {
            id: power
            objectName: "oscOn"
            on: root.shown
            text: qsTr("Phones and tablets over the network")
            tip: qsTr("Asks which network to listen on before it starts")
            onActivated: {
                if (root.osc.on)
                    root.osc.turnOff();
                else if (!root.choosing)
                    return root.choose();
                root.choosing = false;
            }
        }
        Note {
            text: root.shown ? qsTr("OSC has no password. An allowed device, or one that pretends to be it, can change every level.")
                             : qsTr("Lets apps such as TouchOSC and Open Stage Control move the mixer's controls.")
            color: root.shown ? Theme.ink : Theme.dim
        }
        Problem {
            objectName: "oscProblem"
            // Also one about the file, whatever the state
            text: root.osc.state === "waiting" && root.osc.on ? "" : root.osc.problem
        }
    }

    // --- Which network

    Column {
        objectName: "oscChoices"
        width: parent.width
        spacing: 4
        visible: root.choosing

        Heading { text: qsTr("Listen on which network?") }
        Repeater {
            model: root.osc.choices
            Radio {
                required property var modelData
                required property int index
                objectName: "oscChoice" + index
                width: root.width
                on: modelData.chosen
                text: modelData.loopback ? qsTr("This computer only") : qsTr("%1 (%2)").arg(modelData.address).arg(modelData.interface)
                Accessible.name: text
                onActivated: {
                    const osc = root.osc, choice = modelData; // this button goes
                    root.focusSwitch();
                    root.choosing = false;
                    osc.listenOn(choice.interface, choice.network);
                    root.unfolded();
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 6
        visible: root.osc.on && !root.choosing

        Note {
            objectName: "oscState"
            color: Theme.ink
            text: root.osc.state === "listening" ? qsTr("Listens at %1, port %2, and nowhere else. Type this into the app.").arg(root.osc.address).arg(root.osc.port)
                                                 : root.osc.state === "waiting" ? root.osc.problem : ""
        }
        Note {
            objectName: "oscSilence"
            text: root.osc.state === "listening" && !root.osc.heard ? qsTr("Nothing has arrived yet. If it stays like this, look at this computer's firewall.") : ""
        }
        Row {
            spacing: 6
            Action {
                objectName: "oscOtherNetwork"
                text: qsTr("Other network")
                tip: qsTr("Listen on another network than this one")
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
                objectName: "oscPort"
                port: root.osc.port
                tip: qsTr("The port that the app sends to")
                Accessible.name: qsTr("Port")
                onChosen: port => root.osc.setPort(port)
            }
        }
    }

    // --- Who

    Column {
        width: parent.width
        spacing: 6
        visible: root.osc.on && !root.choosing

        Repeater {
            model: root.osc.strangers
            Item {
                id: stranger
                required property string modelData
                width: root.width
                height: 28
                Label {
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    font.weight: Font.DemiBold
                    text: qsTr("%1 asks for access").arg(stranger.modelData)
                }
                Action {
                    objectName: "oscAllow " + stranger.modelData
                    anchors.right: parent.right
                    text: qsTr("Allow")
                    tip: qsTr("Lets this device change every level")
                    Accessible.name: qsTr("Allow %1").arg(stranger.modelData)
                    onActivated: {
                        const osc = root.osc, address = stranger.modelData;
                        root.focusSwitch();
                        osc.allow(address);
                    }
                }
            }
        }
        Heading {
            text: qsTr("Allowed devices")
            visible: root.osc.devices.length > 0
        }
        Note {
            objectName: "oscNobody"
            text: root.osc.devices.length === 0 && root.osc.strangers.length === 0 && !root.osc.anyDevice
                  ? qsTr("No device is allowed yet. Move something in the app, and its device appears here.") : ""
        }
        Repeater {
            model: root.osc.devices
            Item {
                id: device
                required property var modelData
                objectName: "oscDevice " + modelData.address
                width: root.width
                height: 28
                Label {
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    text: device.modelData.address
                }
                Label {
                    anchors.right: feedback.left
                    anchors.rightMargin: 6
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    color: Theme.dim
                    text: qsTr("feedback")
                }
                PortField {
                    id: feedback
                    objectName: "oscFeedback " + device.modelData.address
                    anchors.right: removal.left
                    anchors.rightMargin: 6
                    width: 48
                    port: device.modelData.feedbackPort
                    tip: qsTr("The port that the app receives on, often 9000.\nThen its faders follow the mixer.")
                    Accessible.name: qsTr("Port that %1 receives on").arg(device.modelData.address)
                    onChosen: port => root.osc.setFeedbackPort(device.modelData.address, port)
                }
                Action {
                    id: removal
                    objectName: "oscRemove " + device.modelData.address
                    anchors.right: parent.right
                    text: qsTr("Remove")
                    tip: qsTr("This device can no longer change anything")
                    Accessible.name: qsTr("Remove %1").arg(device.modelData.address)
                    onActivated: {
                        const osc = root.osc, address = device.modelData.address;
                        root.focusSwitch();
                        osc.remove(address);
                    }
                }
            }
        }
        Tick {
            objectName: "oscAny"
            on: root.osc.anyDevice
            text: qsTr("Allow any device on this network")
            tip: qsTr("Every device on this network can then change every level, without asking")
            onActivated: root.osc.anyDevice = !on
        }
    }

    // --- How

    Column {
        width: parent.width
        spacing: 4
        visible: root.osc.on && !root.choosing

        Heading {
            id: touchTitle
            text: qsTr("A touch away from the present level")
        }
        Row {
            id: pickups

            readonly property list<string> values: ["untold", "never", "always"]
            readonly property list<string> texts: [qsTr("Automatic"), qsTr("Jump"), qsTr("Pick up")]
            readonly property list<string> tips: [
                qsTr("Jumps if the app shows our levels, else it has to pick up the level"),
                qsTr("The level jumps to the finger, also if the app shows another level"),
                qsTr("Nothing happens until the finger passes the present level")
            ]
            function step(by: int) {
                const to = pickupButtons.itemAt(values.indexOf(root.osc.pickup) + by) as ToggleButton;
                if (!to)
                    return;
                to.forceActiveFocus(Qt.TabFocusReason);
                to.activated();
            }

            spacing: 4
            Keys.onLeftPressed: step(-1)
            Keys.onRightPressed: step(1)

            Repeater {
                id: pickupButtons
                model: 3
                Radio {
                    required property int index
                    objectName: "oscPickup=" + pickups.values[index]
                    width: Math.floor((root.width - 8) / 3)
                    on: root.osc.pickup === pickups.values[index]
                    focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
                    text: pickups.texts[index]
                    tip: pickups.tips[index]
                    Accessible.name: touchTitle.text + ": " + text
                    onActivated: root.osc.pickup = pickups.values[index]
                }
            }
        }
    }
}
