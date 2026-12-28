// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The output pairs that a strip can show. Those that it plays to are ticked. Like
// StripMenu, it remembers the channel, not the strip.
PopupMenu {
    id: root

    property int row
    property int channel
    property int pair // that it shows
    property list<bool> plays // by pair

    function openFor(strip: Strip, x: real, y: real) {
        row = strip.row;
        channel = strip.strip.channel;
        pair = strip.strip.pair;
        readPlays();
        popup(strip, x, y);
        currentIndex = pair;
    }
    function readPlays() {
        plays = Mixer.pairNames.map((name, i) => Mixer.cell(row, channel, 2 * i) + Mixer.cell(row, channel, 2 * i + 1) > 0);
    }
    // Others may change the levels while it is open.
    Connections {
        target: Mixer
        enabled: root.visible
        function onCellsChanged() { root.readPlays(); }
    }

    // Not from what the list measures: that depends on the height, too.
    readonly property int entriesHeight: Mixer.pairNames.length * 32 // see MenuEntry
    // A MADI card has more of them than fit.
    implicitHeight: entriesHeight + 2 * padding
    height: Math.min(implicitHeight, ((parent?.Window.height ?? 10000) - 2 * margins) / Theme.zoom)
    // The list only scrolls. With a current entry of its own, bound to the menu's, the two
    // would set each other: what scrolls to under the mouse becomes the menu's.
    onCurrentIndexChanged: Qt.callLater(reveal)
    function reveal() {
        if (currentIndex >= 0)
            entries.positionViewAtIndex(currentIndex, ListView.Contain);
    }
    contentItem: ListView {
        id: entries
        implicitHeight: root.entriesHeight
        model: root.contentModel
        currentIndex: -1
        keyNavigationEnabled: false // the menu does that
        interactive: root.entriesHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
    }

    Instantiator {
        model: Mixer.pairNames.length
        delegate: MenuEntry {
            required property int index
            text: Mixer.pairNames[index] ?? ""
            marks: true
            chosen: root.plays[index] ?? false
            strong: index === root.pair
            onTriggered: Mixer.showPair(root.row, root.channel, index)
        }
        onObjectAdded: (index, object) => root.insertItem(index, object as T.MenuItem)
        onObjectRemoved: (index, object) => root.removeItem(object as T.MenuItem)
    }
}
