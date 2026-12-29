// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The part of the settings page about the mixer in a browser.
NetworkSetting {
    id: root
    title: qsTr("Web interface")

    readonly property WebModel web: Mixer.web

    key: "web"
    network: web
    switchText: qsTr("Enable the web interface")
    offText: qsTr("Allows a browser on a phone, a tablet or another computer to operate the mixer.")
    onText: qsTr("The connection is not encrypted. Use a network that you trust. An allowed browser can change all settings, and allow others.")
    listeningText: qsTr("Open %1 in a browser on this network.").arg(web.url)
    hint: web.browsers.length === 0 && web.waiting.length === 0 ? qsTr("If the page does not open, check the firewall settings of this computer.") : ""
    portTip: qsTr("The number at the end of the address")

    // A browser with what can be done about it
    component Browser: Item {
        id: browser
        property alias name: words.text
        property alias state: under.text
        property alias action: button
        signal activated

        width: parent?.width ?? 0
        height: 40
        Label {
            id: words
            width: button.x - 6
            elide: Text.ElideRight
        }
        Label {
            id: under
            y: 19
            color: Theme.dim
        }
        PageAction {
            id: button
            accent: root.accent
            y: 4
            anchors.right: parent.right
            onActivated: browser.activated()
        }
    }

    Column {
        width: parent?.width ?? 0
        spacing: 6
        visible: root.running

        Repeater {
            model: root.web.waiting
            Browser {
                id: waiting
                required property var modelData
                name: modelData.name
                state: qsTr("Requests access with the code %1").arg(modelData.code)
                action.objectName: "webAllow " + modelData.code
                action.text: qsTr("Allow")
                action.tip: qsTr("Allow this browser to operate the mixer and change all settings. Its page must show the same code.")
                action.Accessible.name: qsTr("Allow %1, code %2").arg(modelData.name).arg(modelData.code)
                onActivated: {
                    const web = root.web, id = waiting.modelData.id; // this goes
                    root.focusSwitch();
                    web.allow(id);
                }
            }
        }
        Heading {
            text: qsTr("Allowed browsers")
            visible: root.web.browsers.length > 0
        }
        Repeater {
            model: root.web.browsers
            Browser {
                id: allowed
                required property var modelData
                name: modelData.name
                state: modelData.present ? qsTr("Connected") : qsTr("Not connected")
                action.objectName: "webRemove " + modelData.id
                action.text: qsTr("Remove")
                action.tip: qsTr("Revoke access for this browser")
                action.Accessible.name: qsTr("Remove %1").arg(modelData.name)
                onActivated: {
                    const web = root.web, id = allowed.modelData.id;
                    root.focusSwitch();
                    web.remove(id);
                }
            }
        }
    }
}
