// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// What a right-click on a strip offers.
T.Menu {
    id: root

    property Strip strip: null

    function openFor(which: Strip, x: real, y: real) {
        strip = which;
        popup(which, x, y);
    }

    component Entry: T.MenuItem {
        id: entry
        implicitWidth: 170
        implicitHeight: 32
        background: Rectangle {
            radius: 4
            color: entry.highlighted ? "#525a63" : "transparent"
        }
        contentItem: Label {
            leftPadding: 11
            verticalAlignment: Text.AlignVCenter
            text: entry.text
        }
    }

    margins: 4
    padding: 5
    implicitWidth: contentWidth + 2 * padding
    implicitHeight: contentHeight + 2 * padding
    contentWidth: 170
    background: Rectangle {
        color: Theme.popup
        border.color: "#555d66"
        radius: 7
    }
    contentItem: ListView {
        implicitHeight: contentHeight
        model: root.contentModel
        currentIndex: root.currentIndex
        interactive: false
    }

    Entry {
        text: qsTr("Reset to 0 dB")
        onTriggered: root.strip.resetLevel()
    }
    Entry {
        text: qsTr("Rename")
        onTriggered: root.strip.editName()
    }
}
