// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The part of the settings page about starting at login. Not there if systemd is
// not, or does not know the service.
Column {
    id: root
    objectName: "loginSetting"

    property bool open: false // the page
    property color accent: Theme.ink

    onOpenChanged: if (open) LoginStart.refresh()

    visible: LoginStart.available
    spacing: 12

    SectionTitle {
        section: root
        font.pixelSize: Theme.largeFontSize
        font.weight: Font.DemiBold
        text: qsTr("Mixer service")
    }
    Column {
        width: parent.width
        spacing: 4

        MasterSwitch {
            objectName: "startAtLogin"
            x: -10 // its text is in line with the others
            width: parent.width + 20
            plain: true
            onColor: "transparent"
            accent: root.accent
            count: 1
            holdingColor: root.accent
            on: LoginStart.on
            text: qsTr("Start at login")
            tip: qsTr("After a reboot the card is silent until the mixer service runs")
            Accessible.name: text
            onActivated: LoginStart.on = !on
        }
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.dim
            text: qsTr("Your mix is then back before you open this window.")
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
