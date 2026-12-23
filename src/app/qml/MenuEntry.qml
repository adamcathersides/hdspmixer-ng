// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// One thing that a PopupMenu offers.
T.MenuItem {
    id: root

    property bool offered: true // this time
    property bool marks: false // has a place for a check mark
    property bool chosen: false
    property string note // a second line

    visible: offered
    enabled: offered
    implicitWidth: menu?.contentWidth ?? 0
    implicitHeight: 32 + (note === "" ? 0 : 28)
    height: offered ? implicitHeight : 0
    Accessible.checkable: marks
    Accessible.checked: chosen
    Accessible.description: note
    onTriggered: (menu as PopupMenu)?.used(root, pressX, pressY)
    background: Rectangle {
        radius: Theme.popupItemRadius
        color: root.highlighted ? Theme.popupHover : "transparent"
    }
    contentItem: Item {
        Label {
            x: root.marks ? 28 : 11
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: root.text
        }
        Label {
            x: 11
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: "\u2713"
            visible: root.chosen
        }
        Label {
            x: 28
            y: 26
            width: parent.width - x - 8
            wrapMode: Text.Wrap
            text: root.note
            font.pixelSize: Theme.noteFontSize
            color: Theme.dim
            visible: text !== ""
        }
    }
}
