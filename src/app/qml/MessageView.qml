// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Fills the window while there is no mixer to show, and says why.
Rectangle {
    id: root

    property string title
    property string reason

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
    }
}
