// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A few letters in a small box: what a strip is used for, or that something is on.
Rectangle {
    id: root

    property alias text: label.text
    property bool lit: false
    property color litColor: Theme.monitorOn
    property color litTextColor: Theme.monitorInk

    implicitWidth: Math.ceil(label.implicitWidth) + (Theme.square ? 6 : 8)
    implicitHeight: Theme.badgeHeight
    radius: Theme.badgeRadius
    color: lit ? litColor : Theme.badge
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    Label {
        id: label
        anchors.centerIn: parent
        font.pixelSize: Theme.badgeFontSize
        font.weight: Theme.strongWeight
        color: root.lit ? root.litTextColor : Theme.badgeInk
    }
}
