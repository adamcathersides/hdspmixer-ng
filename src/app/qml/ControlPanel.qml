// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The panel at the right of the window: sections, one below the other, that scroll
// where the window is too low for them. Folded, it is a bar that says what is on.
Item {
    id: root

    property bool expanded: true
    property color accent: Theme.ink
    required property MixerView mixer
    property bool mixerShown: true // and not the matrix
    property alias scrollY: scroll.y
    property bool mini: false // it is all of the window
    signal miniWanted(bool on)
    readonly property int fitHeight: Math.ceil(header.height + scroll.contentHeight)
    signal recalling // a snapshot, right after this
    readonly property alias maxScroll: scroll.maxY

    function takeFocus() { rest.forceActiveFocus(Qt.OtherFocusReason); }
    function toggle() {
        const inside = focusInside();
        const reason = (Window.activeFocusItem as T.Control)?.focusReason ?? Qt.OtherFocusReason;
        expanded = !expanded;
        if (inside) // what nobody sees must not take keys
            header.forceActiveFocus(reason);
    }
    function focusInside(): bool {
        for (let item = Window.activeFocusItem; item; item = item.parent)
            if (item === sections)
                return true;
        return false;
    }

    implicitWidth: expanded ? Theme.panelWidth : Theme.panelFoldedWidth

    Shortcut {
        sequence: "C"
        enabled: root.enabled && !root.mini
        autoRepeat: false
        onActivated: root.toggle()
    }
    // Goes on with the panel folded.
    Talkback { id: talkback }

    Rectangle {
        anchors.fill: parent
        color: Theme.panel
    }
    Item { id: rest } // has the focus when no control should
    MouseArea {
        anchors.fill: parent
        onPressed: rest.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: event => { if (root.expanded) scroll.wheel(event); }
    }

    // --- The header, or all of the bar

    T.AbstractButton {
        id: header
        objectName: "panelHeader"
        width: root.width
        height: root.expanded ? 34 : root.height
        readonly property int shift: Theme.bevel && !root.expanded ? 2 : 0 // its middle, from that of the bar
        readonly property int face: Theme.bevel && root.expanded ? 28 : height // the height of what is drawn
        focusPolicy: Qt.StrongFocus
        onClicked: {
            if (root.mini) {
                root.miniWanted(false);
                return;
            }
            guard.cover(pressX, pressY);
            root.toggle();
        }
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        onHoveredChanged: hovered ? Tips.show(header, root.mini ? qsTr("Full window (N)") : root.expanded ? qsTr("Hide (C)") : qsTr("Show (C)")) : Tips.hide(header)
        Accessible.name: title.text
        Accessible.checkable: true
        Accessible.checked: root.expanded

        background: Item {
            ButtonGround {
                x: 4
                width: parent.width - 12
                height: header.face - (root.expanded ? 0 : 6)
                visible: Theme.bevel !== null
                ground: header.hovered ? Theme.hovered : Theme.raised
            }
        }
        Label {
            id: title
            x: root.expanded ? (Theme.bevel ? 16 : 12) : Math.round((parent.width - width) / 2) - header.shift
            y: Math.round((header.face - height) / 2)
            rotation: root.expanded ? 0 : -90
            text: qsTr("Control room")
            font.weight: root.expanded ? Font.DemiBold : Font.Medium
            color: root.expanded || header.hovered || header.visualFocus ? Theme.ink : Theme.dim
        }
        // Points to where the panel will go, or come from.
        Label {
            x: root.expanded ? parent.width - width - 14 : Math.round((parent.width - width) / 2) - header.shift
            y: root.expanded ? Math.round((header.face - height) / 2) : 8
            text: root.expanded ? "\u203a" : "\u2039"
            font.pixelSize: Theme.arrowFontSize
            color: header.hovered || header.visualFocus ? Theme.ink : Theme.dim
            visible: !root.mini
        }
        FocusRing {
            anchors.margins: 1
            accent: root.accent
            visible: header.visualFocus
        }
    }
    MiniButton {
        x: header.width - width - (root.mini ? 10 : 28)
        y: Math.round((header.face - height) / 2)
        visible: root.expanded
        mini: root.mini
        accent: root.accent
        onActivated: root.miniWanted(!root.mini)
    }
    MonitorLights {
        objectName: "barLights"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: -header.shift
        y: 38
        vertical: true
        showTalk: true
        visible: !root.expanded
    }

    // --- The sections

    Scroller {
        id: scroll
        viewWidth: view.width
        viewHeight: view.height
        contentWidth: view.width
        contentHeight: sections.height + (Theme.bevel ? 20 : 12)
    }
    Item {
        id: view
        y: header.height
        width: root.width
        height: Math.max(0, root.height - y)
        visible: root.expanded
        clip: root.maxScroll > 0

        Column {
            id: sections
            x: Theme.bevel ? 14 : 12
            readonly property int above: Theme.bevel ? 9 : 2 // room for a focus ring, or for the box
            y: above - root.scrollY
            width: parent.width - (Theme.bevel ? 32 : 24)
            spacing: Theme.panelGap

            MonitorSection {
                accent: root.accent
                talkback: talkback
            }
            MainLevel {
                objectName: "mainLevels"
                visible: root.mini && Mixer.mainPair >= 0
                accent: root.accent
            }
            SnapshotList {
                objectName: "snapshots"
                accent: root.accent
                onRecalling: root.recalling()
                onMenuUsed: (entry, x, y) => {
                    const at = entry.mapToItem(root, x, y);
                    guard.cover(at.x, at.y);
                }
                onGrown: row => {
                    sections.forceLayout();
                    root.reveal(row);
                }
            }
            GroupGrid {
                visible: !root.mini
                accent: root.accent
            }
            MeterPoint {
                visible: !root.mini
                accent: root.accent
            }
            ViewButtons {
                objectName: "view"
                visible: Look.viewButtons && !root.mini
                enabled: root.mixerShown
                accent: root.accent
                mixer: root.mixer
            }
        }
    }
    ScrollHandle {
        anchors.right: parent.right
        y: view.y
        height: view.height
        orientation: Qt.Vertical
        visible: root.expanded && size < 1
        size: view.height / Math.max(scroll.contentHeight, 1)
        position: scroll.y / Math.max(scroll.contentHeight, 1)
        onPositionChanged: if (pressed) scroll.y = position * scroll.contentHeight
    }

    // Brings what the keyboard comes to into view, and a field to type in.
    readonly property Item focusItem: Window.activeFocusItem
    onFocusItemChanged: Qt.callLater(revealFocus) // it does not know yet who gave it the focus
    function revealFocus() {
        if (!expanded || !focusInside() || !(focusItem as T.Control)?.visualFocus && !(focusItem instanceof TextInput))
            return;
        reveal(focusItem);
    }
    function reveal(item: Item) {
        scroll.reveal(0, 0, item.mapToItem(sections, 0, 0).y + sections.above - 4, item.height + 8);
    }

    // The second click of a double-click must not hit what the first one has moved
    // under the pointer. As in MixerView.
    MouseArea {
        id: guard
        objectName: "guard"
        readonly property int reach: Math.ceil(Application.styleHints.mouseDoubleClickDistance / Theme.zoom)
        property real fromRight: 0 // the right edge stays where it is
        x: root.width - fromRight - reach
        width: 2 * reach + 1
        height: width
        visible: guarding.running
        function cover(headerX: real, headerY: real) {
            fromRight = Math.round(root.width - headerX);
            y = Math.round(headerY) - reach;
            guarding.restart();
        }
        Timer {
            id: guarding
            interval: Application.styleHints.mouseDoubleClickInterval
        }
    }
}
