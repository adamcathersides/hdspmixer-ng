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
    readonly property int current: Math.max(0, Math.min(visited, model.count - 1))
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
            model: Math.ceil(root.model.count / 2)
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
