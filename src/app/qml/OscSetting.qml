// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The part of the settings page about remote control by OSC applications.
NetworkSetting {
    id: root
    title: qsTr("Remote control (OSC)")

    readonly property OscModel osc: Mixer.osc

    key: "osc"
    network: osc
    switchText: qsTr("Enable network remote control")
    offText: qsTr("Allows applications such as TouchOSC and Open Stage Control to operate the mixer.")
    onText: qsTr("OSC does not support authentication. An allowed device, or one impersonating it, can change any level.")
    listeningText: qsTr("Listening on %1, port %2 only. Enter these values in the remote application.").arg(osc.address).arg(osc.port)
    hint: osc.heard ? "" : qsTr("No messages received. If this persists, check the firewall settings of this computer.")
    portTip: qsTr("The port to which the application sends")

    // --- Who

    Column {
        width: parent?.width ?? 0
        spacing: 6
        visible: root.running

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
                    text: qsTr("%1 requests access").arg(stranger.modelData)
                }
                PageAction {
                    accent: root.accent
                    objectName: "oscAllow " + stranger.modelData
                    anchors.right: parent.right
                    text: qsTr("Allow")
                    tip: qsTr("Allow this device to change any level")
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
                  ? qsTr("No devices allowed. Operate a control in the remote application to list its device here.") : ""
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
                    accent: root.accent
                    objectName: "oscFeedback " + device.modelData.address
                    anchors.right: removal.left
                    anchors.rightMargin: 6
                    width: 48
                    port: device.modelData.feedbackPort
                    tip: qsTr("The port on which the application receives, typically 9000.\nRequired for its faders to follow the mixer.")
                    Accessible.name: qsTr("Port that %1 receives on").arg(device.modelData.address)
                    onChosen: port => root.osc.setFeedbackPort(device.modelData.address, port)
                }
                PageAction {
                    id: removal
                    accent: root.accent
                    objectName: "oscRemove " + device.modelData.address
                    anchors.right: parent.right
                    text: qsTr("Remove")
                    tip: qsTr("Revoke access for this device")
                    Accessible.name: qsTr("Remove %1").arg(device.modelData.address)
                    onActivated: {
                        const osc = root.osc, address = device.modelData.address;
                        root.focusSwitch();
                        osc.remove(address);
                    }
                }
            }
        }
        SettingSwitch {
            accent: root.accent
            objectName: "oscAny"
            on: root.osc.anyDevice
            text: qsTr("Allow any device on this network")
            tip: qsTr("Any device on this network can change any level without approval")
            onActivated: root.osc.anyDevice = !on
        }
    }

    // --- How

    Column {
        width: parent?.width ?? 0
        spacing: 4
        visible: root.running

        Heading {
            id: touchTitle
            text: qsTr("Takeover")
        }
        Row {
            id: pickups

            readonly property list<string> values: ["untold", "never", "always"]
            readonly property list<string> texts: [qsTr("Automatic"), qsTr("Jump"), qsTr("Pickup")]
            readonly property list<string> tips: [
                qsTr("Jump if the application receives feedback, otherwise Pickup"),
                qsTr("Immediately follows the application. May cause a sudden level change."),
                qsTr("No change until the control passes the current value")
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
                ToggleButton {
                    required property int index
                    objectName: "oscPickup=" + pickups.values[index]
                    width: Math.floor((root.width - 8) / 3)
                    implicitHeight: 28
                    accent: root.accent
                    on: root.osc.pickup === pickups.values[index]
                    focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
                    text: pickups.texts[index]
                    tip: pickups.tips[index]
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: touchTitle.text + ": " + text
                    onActivated: root.osc.pickup = pickups.values[index]
                }
            }
        }
    }
}
