// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The part of the settings page about starting at login. Not there if systemd is
// not, or does not know the service.
PagePart {
    id: root
    objectName: "loginSetting"
    title: qsTr("Mixer service")

    property bool open: false // the page
    property color accent: Theme.ink

    onOpenChanged: if (open) LoginStart.refresh()

    visible: LoginStart.available

    Column {
        width: parent.width
        spacing: 4

        SettingSwitch {
            objectName: "startAtLogin"
            accent: root.accent
            on: LoginStart.on
            text: qsTr("Start at login")
            tip: qsTr("The card is silent after a reboot until the mixer service is running")
            onActivated: LoginStart.on = !on
        }
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.dim
            text: qsTr("The mix is then restored without opening this window.")
        }
        Label {
            objectName: "loginProblem"
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.error
            visible: text !== ""
            text: LoginStart.problem
        }
    }
}
