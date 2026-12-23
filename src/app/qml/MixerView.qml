// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The three rows of strips. They fill the space there is, and scroll together
// where it is too small.
FocusScope {
    id: root

    property color accent: Theme.hue(Mixer.selectedPair)
    Behavior on accent { ColorAnimation { duration: Theme.transition } }

    readonly property list<MixerRow> rows: [inputs, playbacks, outputs]
    property real scrollX: 0
    property real scrollY: 0
    readonly property real maxScrollX: Math.max(0, contentWidth - viewWidth)
    readonly property real maxScrollY: Math.max(0, contentHeight - viewHeight)

    function toggleRow(row: int) {
        menu.close();
        folding.restart();
        rows[row].expanded = !rows[row].expanded;
    }

    // --- Widths. Whole pixels, so that every strip is sharp.

    readonly property int pairs: Math.max(1, Math.ceil(Math.max(Mixer.inputs.count, Mixer.playbacks.count, Mixer.outputs.count) / 2))
    // Room for the scroll bar, decided without the other one's to avoid a loop.
    readonly property int rightMargin: viewHeight < contentHeight ? 14 : 8
    readonly property int gaps: (pairs - 1) * Theme.pairGap
    readonly property int pairWidth: Math.max(2 * Theme.minStripWidth + 1, Math.min(2 * Theme.maxStripWidth + 1, Math.floor((width - Theme.labelWidth - rightMargin - gaps) / pairs)))
    readonly property int contentWidth: pairs * pairWidth + gaps
    readonly property int labelWidth: Theme.labelWidth + Math.max(0, Math.floor((width - Theme.labelWidth - rightMargin - contentWidth) / 2))
    readonly property int viewWidth: width - labelWidth - rightMargin

    // --- Heights

    readonly property int gap: 8
    readonly property int foldedHeight: 28
    readonly property bool narrow: width < Theme.labelWidth + 14 + gaps + pairs * (2 * Theme.minStripWidth + 1)
    readonly property int viewHeight: height - (narrow ? 14 : 6)
    // Leaves a fader 90 px of travel.
    function lowest(row: MixerRow): int {
        return !row.expanded ? foldedHeight : row.output ? 187 : 210;
    }
    readonly property int contentHeight: lowest(inputs) + lowest(playbacks) + lowest(outputs) + 2 * gap
    readonly property real spare: Math.max(0, viewHeight - contentHeight)
    readonly property int unfolded: inputs.expanded + playbacks.expanded + outputs.expanded
    function heightOf(row: MixerRow): int {
        return lowest(row) + (row.expanded ? Math.floor(spare / unfolded) : 0);
    }

    onMaxScrollXChanged: scrollX = Math.min(scrollX, maxScrollX)
    onMaxScrollYChanged: scrollY = Math.min(scrollY, maxScrollY)

    Timer {
        id: folding
        interval: Theme.transition + 50
    }
    // A wheel that scrolls must not turn a fader that comes under the pointer.
    Timer {
        id: scrolling
        interval: 350
    }

    MouseArea {
        anchors.fill: parent
        onPressed: rest.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: event => {
            const smooth = event.pixelDelta.x !== 0 || event.pixelDelta.y !== 0;
            const x = smooth ? event.pixelDelta.x : event.angleDelta.x * 0.7;
            const y = smooth ? event.pixelDelta.y : event.angleDelta.y * 0.7;
            // With nothing to scroll up or down, an ordinary wheel goes sideways.
            const sideways = root.maxScrollY > 0 ? x : x + y;
            root.scrollX = Math.max(0, Math.min(root.maxScrollX, root.scrollX - sideways));
            root.scrollY = Math.max(0, Math.min(root.maxScrollY, root.scrollY - y));
            scrolling.restart();
            Tips.hideAny();
        }
    }

    component Row: MixerRow {
        width: root.width - root.rightMargin
        height: root.heightOf(this)
        scrollX: root.scrollX
        labelWidth: root.labelWidth
        pairWidth: root.pairWidth
        accent: root.accent
        wheelAdjusts: !scrolling.running
        onToggled: {
            guard.restart();
            root.toggleRow(row);
        }
        onLetGo: pair => root.letGo(pair)
        onReshaped: menu.close()
        onMenuRequested: (strip, x, y) => menu.openFor(strip, x, y)
        Behavior on height {
            enabled: folding.running
            NumberAnimation { duration: Theme.transition; easing.type: Easing.OutCubic }
        }
    }

    Item {
        width: root.width
        height: root.viewHeight
        clip: root.maxScrollY > 0

        Rectangle {
            y: outputs.y
            width: root.width
            height: outputs.height
            color: Theme.outputsGround
        }
        Row {
            id: inputs
            objectName: "inputs"
            y: -root.scrollY
            row: 0
            model: Mixer.inputs
            title: qsTr("Inputs")
        }
        Row {
            id: playbacks
            objectName: "playbacks"
            y: inputs.y + inputs.height + root.gap
            row: 1
            model: Mixer.playbacks
            title: qsTr("Playback")
        }
        Row {
            id: outputs
            objectName: "outputs"
            y: playbacks.y + playbacks.height + root.gap
            row: 2
            model: Mixer.outputs
            title: qsTr("Outputs")
        }
    }

    ScrollHandle {
        id: horizontal
        x: root.labelWidth
        y: root.height - height - 1
        width: root.viewWidth
        orientation: Qt.Horizontal
        size: root.viewWidth / Math.max(root.contentWidth, 1)
        position: root.scrollX / Math.max(root.contentWidth, 1)
        onPositionChanged: if (pressed) root.scrollX = position * root.contentWidth
    }
    ScrollHandle {
        id: vertical
        x: root.width - width - 1
        height: root.viewHeight
        orientation: Qt.Vertical
        size: root.viewHeight / Math.max(root.contentHeight, 1)
        position: root.scrollY / Math.max(root.contentHeight, 1)
        onPositionChanged: if (pressed) root.scrollY = position * root.contentHeight
    }

    // After a click that moved the strips or closed the menu, a second one of a
    // double-click must not hit what is there now.
    MouseArea {
        x: root.labelWidth
        width: root.viewWidth
        height: root.viewHeight
        visible: guard.running
        Timer {
            id: guard
            interval: Application.styleHints.mouseDoubleClickInterval
        }
    }

    StripMenu {
        id: menu
        onUsed: guard.restart()
        onRenameRequested: (row, channel) => root.stripOf(row, channel)?.editName()
    }

    // --- Strips move and are used again for other channels. Nothing may stay
    // with a strip that is out of view, or go along to its next channel.

    // Has the focus when no control should.
    Item { id: rest }
    property var lastFocus: null // where the keyboard was: row, channel, control

    function letGo(pair: PairStrip) {
        menu.close();
        const control = rows[pair.row].list.focus ? pair.focusedControl() : null;
        if (!control)
            return;
        const strip = stripAround(control);
        lastFocus = strip ? { row: strip.row, channel: strip.strip.channel, control: strip.controls.indexOf(control) } : null;
        pair.cancelEdits();
        rest.focus = true;
    }
    function dropHiddenFocus() {
        if (revealing)
            return;
        for (const row of rows) {
            const pair = row.expanded ? row.focusedPair() : null;
            if (!pair)
                continue;
            const x = pair.index * (pairWidth + Theme.pairGap) - scrollX;
            if (x + pairWidth <= 0 || x >= viewWidth || row.y + row.height <= 0 || row.y >= viewHeight)
                letGo(pair);
        }
    }
    onScrollXChanged: {
        menu.close();
        dropHiddenFocus();
    }
    onScrollYChanged: {
        menu.close();
        dropHiddenFocus();
    }
    onWidthChanged: menu.close()
    onHeightChanged: menu.close()
    onEnabledChanged: if (!enabled) menu.close()
    Connections {
        target: Mixer
        function onSelectedPairChanged() { menu.close(); }
        function onConnectedChanged() { menu.close(); }
    }

    // --- Keyboard

    // The strip that an item is in, or null.
    function stripAround(item: Item): Strip {
        for (let i = item; i; i = i.parent)
            if (i instanceof Strip)
                return i as Strip;
        return null;
    }

    // The strip that shows a channel, or null if it is not in view.
    function stripOf(row: int, channel: int): Strip {
        const pair = rows[row].list.itemAtIndex(channel >> 1) as PairStrip;
        return pair ? pair.stripOf(channel & 1) : null;
    }

    // Focuses a control of the channel, by its place in Strip.controls, or the
    // nearest that this strip has.
    function focusControl(row: int, channel: int, control: int): bool {
        const target = rows[row];
        if (!target.expanded || channel < 0 || channel >= target.model.count)
            return false;
        reveal((channel >> 1) * (pairWidth + Theme.pairGap), pairWidth, target.y + scrollY, target.height);
        target.list.forceLayout();
        const strip = stripOf(row, channel);
        if (!strip)
            return false;
        const controls = strip.controls;
        for (let away = 0; away < controls.length; ++away)
            for (const i of [control - away, control + away])
                if (i >= 0 && i < controls.length && controls[i].visible) {
                    controls[i].forceActiveFocus(Qt.TabFocusReason);
                    return true;
                }
        return false;
    }

    // Scrolls as little as it takes. All relative to the content.
    property bool revealing: false
    function reveal(x: real, w: real, y: real, h: real) {
        revealing = true; // half way, the focus may look hidden
        scrollX = Math.max(0, Math.min(maxScrollX, Math.max(x + w - viewWidth, Math.min(scrollX, x))));
        scrollY = Math.max(0, Math.min(maxScrollY, Math.max(y + h - viewHeight, Math.min(scrollY, y))));
        revealing = false;
        dropHiddenFocus();
    }

    readonly property Item focusItem: Window.activeFocusItem
    onFocusItemChanged: Qt.callLater(revealFocus) // it does not know yet who gave it the focus
    function revealFocus() {
        const control = focusItem as T.Control;
        const strip = control?.visualFocus ? stripAround(control) : null;
        if (!strip)
            return;
        const row = rows[strip.row];
        reveal((strip.strip.channel >> 1) * (pairWidth + Theme.pairGap), pairWidth, row.y + scrollY, row.height);
    }

    // Left and right go to the next strip, up and down through one strip's
    // controls and on to the next row, unless the control itself uses the key.
    // With Ctrl, up and down go straight to the next row.
    Keys.onPressed: event => {
        const horizontal = (event.key === Qt.Key_Right) - (event.key === Qt.Key_Left);
        const vertical = (event.key === Qt.Key_Down) - (event.key === Qt.Key_Up);
        const strip = stripAround(focusItem);
        if (event.key === Qt.Key_Menu || event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
            if (strip)
                menu.openFor(strip, strip.width / 2, 24);
            event.accepted = strip !== null;
            return;
        }
        if (!horizontal && !vertical)
            return;
        event.accepted = true;
        if (!strip) {
            focusFirst();
            return;
        }
        const channel = strip.strip.channel, at = strip.controls.indexOf(focusItem);
        if (horizontal) {
            focusControl(strip.row, channel + (horizontal > 0 && strip.stereo ? 2 : horizontal), at);
            return;
        }
        if (!(event.modifiers & Qt.ControlModifier))
            for (let i = at + vertical; i >= 0 && i < strip.controls.length; i += vertical)
                if (strip.controls[i].visible) {
                    strip.controls[i].forceActiveFocus(Qt.TabFocusReason);
                    return;
                }
        const straight = event.modifiers & Qt.ControlModifier;
        for (let row = strip.row + vertical; row >= 0 && row < rows.length; row += vertical)
            if (focusControl(row, channel, straight ? at : vertical > 0 ? 0 : strip.controls.length - 1))
                return;
    }

    // Where the keyboard was, or else on the first fader.
    function focusFirst() {
        const last = lastFocus;
        lastFocus = null;
        if (last && focusControl(last.row, last.channel, last.control))
            return;
        for (let row = 0; row < rows.length; ++row)
            if (focusControl(row, 0, 3)) // the fader
                return;
    }
}
