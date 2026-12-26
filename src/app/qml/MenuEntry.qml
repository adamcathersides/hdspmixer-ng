// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// One thing that a PopupMenu offers.
T.MenuItem {
    id: root

    property bool offered: true // this time
    property bool usable: true // or it is only there to be read
    property bool marks: false // has a place for a check mark
    property bool chosen: false
    property bool strong: false // the present one
    property string note // a second line

    visible: offered
    enabled: offered && usable
    implicitWidth: menu?.contentWidth ?? 0
    implicitHeight: 32 + (note === "" ? 0 : Math.max(28, Math.ceil(remark.implicitHeight) + 2))
    height: offered ? implicitHeight : 0
    Accessible.checkable: marks
    Accessible.checked: chosen
    Accessible.description: note
    // The key that opened the menu may still be down.
    Keys.onPressed: event => event.accepted = event.isAutoRepeat && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
    onTriggered: (menu as PopupMenu)?.used(root, pressX, pressY)
    background: Rectangle {
        radius: Theme.popupItemRadius
        color: root.highlighted ? Theme.popupHover : "transparent"
    }
    contentItem: Item {
        Label {
            x: root.marks ? 28 : 11
            width: parent.width - x - 8
            height: 32
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            font.weight: root.strong ? Font.Bold : Font.Medium
            text: root.text
            color: root.usable ? Theme.ink : Theme.dim
        }
        Label {
            x: 11
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: "\u2713"
            visible: root.chosen
        }
        Label {
            id: remark
            x: root.marks ? 28 : 11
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
