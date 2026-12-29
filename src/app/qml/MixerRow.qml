// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// All inputs, playbacks or outputs, with a header to fold them away.
Item {
    id: root

    required property int row
    required property StripModel model
    required property string title
    property bool expanded: true
    property real scrollX: 0
    property int labelWidth: Theme.labelWidth
    property int pairWidth: 2 * Theme.minStripWidth + 1
    property color accent: Theme.ink
    property bool wheelAdjusts: true
    property int badgeRoom: 0 // see Strip
    property bool peakBoxes: false
    // The channel where the keyboard was last. Tab goes through the controls of this strip
    // only, and then on to the next row: the arrows go to the other strips.
    property int visited: 0
    readonly property int current: Math.max(0, near(Math.min(visited, model.count - 1)))
    // Hidden pairs are left out, but not while they are revealed.
    property bool revealed: false
    readonly property int hiddenCount: model.hiddenPairs.reduce((sum, pair) => sum + Math.min(2, model.count - 2 * pair), 0)
    onHiddenCountChanged: if (hiddenCount === 0) revealed = false
    property list<int> shown // pairs
    signal rearranging // now they get other places
    function arrange() {
        const pairs = [];
        for (let pair = 0; 2 * pair < model.count; ++pair)
            if (revealed || !model.hiddenPairs.includes(pair))
                pairs.push(pair);
        if (pairs.length === shown.length && pairs.every((pair, i) => pair === shown[i]))
            return;
        rearranging();
        shown = pairs;
    }
    Component.onCompleted: arrange()
    onRevealedChanged: arrange()
    Connections {
        target: root.model
        function onCountChanged() { root.arrange(); }
        function onHiddenPairsChanged() { root.arrange(); }
    }
    // The place of a channel's pair among those shown, or -1
    function placeOf(channel: int): int {
        return shown.indexOf(channel >> 1);
    }
    // The channel itself, or if it is hidden the next one shown: to the right, to the left
    // or, without a direction, whichever there is. -1 if there is none.
    function near(channel: int, direction = 0): int {
        if (placeOf(channel) >= 0)
            return channel;
        const after = shown.find(pair => pair > channel >> 1), before = shown.filter(pair => pair < channel >> 1).pop();
        if (direction >= 0 && after !== undefined)
            return 2 * after;
        return direction <= 0 && before !== undefined ? 2 * before + 1 : -1;
    }
    signal revealRequested(real x, real y)
    readonly property bool output: row === 2
    // Space above and below the strips
    readonly property int margin: output ? 6 : 0
    readonly property alias list: list
    signal toggled(real x, real y) // where it was clicked
    signal menuRequested(Strip strip, real x, real y, string part)
    signal letGo(PairStrip pair)
    signal reshaped // strips joined or split

    // The pair with the control that has the focus, or would have it if the window
    // had. Or null.
    function focusedPair(): PairStrip {
        if (!list.focus)
            return null;
        for (let i = 0; i < list.count; ++i) {
            const pair = list.itemAtIndex(i) as PairStrip;
            if (pair?.focusedControl())
                return pair;
        }
        return null;
    }

    onScrollXChanged: list.place()

    // What nobody sees must not take keys.
    onExpandedChanged: {
        const pair = expanded ? null : focusedPair();
        if (!pair)
            return;
        const reason = pair.focusedControl().focusReason;
        pair.cancelEdits();
        header.focus = true;
        header.focusReason = reason;
    }

    clip: true

    Rectangle {
        anchors.fill: parent
        color: root.output ? Theme.outputsGround : Theme.ground
    }

    T.AbstractButton {
        id: header
        objectName: "rowHeader"
        width: root.expanded ? root.labelWidth : root.width
        height: root.height
        focusPolicy: Qt.StrongFocus
        onClicked: root.toggled(pressX, pressY)
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        onHoveredChanged: hovered ? Tips.show(root.expanded ? header : label, root.expanded ? qsTr("Hide (%1)").arg(root.row + 1) : qsTr("Show (%1)").arg(root.row + 1))
                                  : Tips.hideAny()
        Accessible.name: root.title
        Accessible.checkable: true
        Accessible.checked: root.expanded

        Label {
            id: label
            readonly property int middle: Math.round(root.labelWidth - Theme.labelWidth / 2)
            x: root.expanded ? middle - width / 2 : root.labelWidth
            y: Math.round((parent.height - height) / 2)
            rotation: root.expanded ? -90 : 0
            text: root.title
            color: header.hovered || header.visualFocus ? Theme.ink : Theme.dim
        }
        // Points to where the strips will go, or come from.
        Label {
            x: label.middle - width / 2
            y: Math.round((parent.height - height) / 2)
            text: "\u203a"
            font.pixelSize: 16
            color: label.color
            visible: !root.expanded
        }
        FocusRing {
            anchors.margins: 1
            accent: root.accent
            visible: header.visualFocus
        }
    }

    // How many are hidden. A click shows them, until the next.
    T.AbstractButton {
        id: hiddenButton
        objectName: "hiddenChannels"
        visible: root.expanded && root.hiddenCount > 0
        width: 26
        height: 20
        x: label.middle - width / 2
        y: root.height - height - root.margin - 4
        focusPolicy: Qt.StrongFocus
        text: "+" + root.hiddenCount
        onClicked: root.revealRequested(x + pressX, y + pressY)
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        readonly property string tip: (root.revealed ? qsTr("Hide %1 channels again") : qsTr("Show %1 hidden channels")).arg(root.hiddenCount)
            + (root.model.hiddenSoloed ? "\n" + qsTr("One of them is soloed") : "")
        onHoveredChanged: hovered ? Tips.show(hiddenButton, tip) : Tips.hideAny()
        Accessible.name: tip
        Accessible.checkable: true
        Accessible.checked: root.revealed
        background: Rectangle {
            radius: 4
            color: root.model.hiddenSoloed ? Theme.solo : root.revealed || hiddenButton.hovered ? Theme.raised : "transparent"
        }
        contentItem: Label {
            text: hiddenButton.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: Theme.noteFontSize
            color: root.model.hiddenSoloed ? Theme.soloInk : hiddenButton.hovered || hiddenButton.visualFocus || root.revealed ? Theme.ink : Theme.dim
        }
        FocusRing {
            accent: root.accent
            visible: hiddenButton.visualFocus
        }
    }

    // Leaves room for the frame around the selected output.
    Item {
        id: view
        readonly property int outset: root.output ? Theme.selectedOutset : 0
        x: root.labelWidth - outset
        y: root.margin - outset
        width: root.width - x
        height: root.height - 2 * y
        clip: true

        ListView {
            id: list
            objectName: "strips"
            x: view.outset
            y: view.outset
            width: root.width - root.labelWidth
            height: root.height - 2 * root.margin
            visible: root.expanded
            orientation: ListView.Horizontal
            interactive: false // MixerView scrolls all rows at once
            // All strips exist all the time: there are few, and Tab goes from the
            // left one of a pair to the right one. They change places only with the model.
            reuseItems: true
            cacheBuffer: 10000
            spacing: Theme.pairGap
            // It would keep a current strip however far out of view, focus and all, and
            // makes the first one that whenever the model changes.
            currentIndex: -1
            onCurrentIndexChanged: currentIndex = -1
            // The first strip is at originX, which moves when strips change their width.
            // Not a binding, as setting contentX may move it, too.
            function place() {
                contentX = root.scrollX + originX;
            }
            onOriginXChanged: Qt.callLater(place)
            onContentWidthChanged: Qt.callLater(place)
            model: root.shown
            delegate: PairStrip {
                width: root.pairWidth
                height: list.height
                row: root.row
                model: root.model
                mixAccent: root.accent
                wheelAdjusts: root.wheelAdjusts
                badgeRoom: root.badgeRoom
                peakBoxes: root.peakBoxes
                current: root.current
                id: pair
                onLetGo: root.letGo(pair)
                onJoinedChanged: root.reshaped()
                onMenuRequested: (strip, x, y, part) => root.menuRequested(strip, x, y, part)
            }
        }
    }
}
