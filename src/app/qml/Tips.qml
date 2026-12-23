// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick

// The one tooltip of the window: what it says and about which item. Tip.qml
// draws it.
QtObject {
    id: root

    property Item item: null
    property string text: ""
    property bool visible: false
    property int delay: 600

    // After a while, if hide is not called before.
    function show(about: Item, what: string) {
        item = about;
        text = what;
        visible = false;
        if (what !== "")
            timer.restart();
    }
    function showNow(about: Item, what: string) {
        timer.stop();
        item = about;
        text = what;
        visible = what !== "";
    }
    function hide(about: Item) {
        if (item !== about)
            return; // another one has it already
        hideAny();
    }
    function hideAny() {
        timer.stop();
        visible = false;
        item = null;
    }

    readonly property Timer timer: Timer {
        interval: root.delay
        onTriggered: root.visible = root.item !== null && root.item.visible
    }
}
