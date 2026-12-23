// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// What a right-click on a strip offers. It remembers the channel, not the strip,
// which may show another one later. MixerView closes it when strips move.
T.Menu {
    id: root

    property int row
    property int channel
    property string levelPath
    signal renameRequested(int row, int channel)
    signal used(Item entry, real x, real y) // where it was clicked

    function openFor(strip: Strip, x: real, y: real) {
        row = strip.row;
        channel = strip.strip.channel;
        levelPath = strip.levelPath;
        popup(strip, x, y);
    }

    component Entry: T.MenuItem {
        id: entry
        implicitWidth: 170
        implicitHeight: 32
        onTriggered: root.used(entry, pressX, pressY)
        background: Rectangle {
            radius: 4
            color: entry.highlighted ? Theme.popupHover : "transparent"
        }
        contentItem: Label {
            leftPadding: 11
            verticalAlignment: Text.AlignVCenter
            text: entry.text
        }
    }

    // The click that closes it does nothing else.
    modal: true
    dim: false
    margins: 4
    padding: 5
    implicitWidth: contentWidth + 2 * padding
    implicitHeight: contentHeight + 2 * padding
    contentWidth: 170
    background: Rectangle {
        color: Theme.popup
        border.color: Theme.popupLine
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
        onTriggered: Mixer.set(root.levelPath, 1)
    }
    Entry {
        text: qsTr("Rename")
        onTriggered: root.renameRequested(root.row, root.channel)
    }
}
