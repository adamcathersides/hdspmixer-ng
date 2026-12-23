// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Stands where there is nothing to show, and says why. May offer something to do.
Rectangle {
    id: root

    property string title
    property string reason
    property string action // no button if empty
    signal acted

    color: Theme.ground

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 520)
        spacing: 10

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.title
            font.pixelSize: 22
            font.weight: Font.DemiBold
        }
        Label {
            objectName: "reason"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.25
            text: root.reason
            color: Theme.dim
            font.pixelSize: 15
        }
        Item { // a little more space
            width: 1
            height: 4
            visible: button.visible
        }
        ToggleButton {
            id: button
            objectName: "action"
            anchors.horizontalCenter: parent.horizontalCenter
            implicitWidth: Math.max(120, contentItem.implicitWidth + 32)
            implicitHeight: 32
            visible: root.action !== ""
            on: true
            text: root.action
            Accessible.role: Accessible.Button
            Accessible.checkable: false
            onActivated: root.acted()
        }
    }
}
