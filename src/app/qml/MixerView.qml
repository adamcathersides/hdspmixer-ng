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

    readonly property alias stripMenu: menu
    readonly property alias outputMenu: outputMenu
    // How much of the width something hides, at the right. Everything stays where
    // it is, but scrolls further, and no key acts on what is there.
    property real covered: 0

    readonly property list<MixerRow> rows: [inputs, playbacks, outputs]
    property alias scrollX: scroll.x
    property alias scrollY: scroll.y
    readonly property alias maxScrollX: scroll.maxX
    readonly property alias maxScrollY: scroll.maxY

    function closeMenus() {
        menu.close();
        outputMenu.close();
    }
    function toggleRow(row: int) {
        closeMenus();
        endWheelRun();
        folding.restart();
        rows[row].expanded = !rows[row].expanded;
    }

    // Whatever is being dragged stays where it is, until it is pressed again.
    function endDrags() {
        for (const row of rows)
            for (let i = 0; i < row.list.count; ++i)
                (row.list.itemAtIndex(i) as PairStrip)?.endDrags();
    }

    // --- Widths. Whole pixels, so that every strip is sharp.

    readonly property int pairs: Math.max(1, inputs.shown.length, playbacks.shown.length, outputs.shown.length)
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
    readonly property bool narrow: width < fitWidth
    // The least size that shows all of it without scrolling
    readonly property int fitWidth: Theme.labelWidth + 14 + gaps + pairs * (2 * Theme.minStripWidth + 1)
    readonly property int fitHeight: contentHeight + 6 + (Look.peakReadout ? peakBoxRoom + 1 : 0)
    readonly property int viewHeight: height - (narrow ? 14 : 6)
    // For the outputs' roles, if any has one
    readonly property int badgeRoom: Mixer.mainPair >= 0 || Mixer.speakerBPair >= 0 || Mixer.phonesPairs.some(pair => pair >= 0) ? Theme.badgeHeight + 4 : 0
    readonly property int outputRoom: Mixer.perStrip ? Theme.outputRoom : 0
    // Leaves a fader 90 px of travel. The badges take 6 px of that from each row, so that
    // all still fits into 1280 x 720.
    function lowest(row: MixerRow): int {
        return !row.expanded ? foldedHeight : (row.output ? 187 + badgeRoom : 210 + outputRoom) - badgeRoom / 3;
    }
    readonly property int contentHeight: lowest(inputs) + lowest(playbacks) + lowest(outputs) + 2 * gap
    readonly property real spare: Math.max(0, viewHeight - contentHeight)
    readonly property int unfolded: inputs.expanded + playbacks.expanded + outputs.expanded
    // Where a fader keeps the 90 px without them
    readonly property bool peakBoxes: Look.peakReadout && spare >= peakBoxRoom
    readonly property int peakBoxRoom: 20 * unfolded
    function heightOf(row: MixerRow): int {
        return lowest(row) + (row.expanded ? Math.floor(spare / unfolded) : 0);
    }

    Scroller {
        id: scroll
        viewWidth: root.viewWidth
        viewHeight: root.viewHeight
        covered: root.covered - root.rightMargin
        contentWidth: root.contentWidth
        contentHeight: root.contentHeight
    }
    Timer {
        id: folding
        interval: Theme.transition + 50
        onTriggered: root.settleFocus()
    }

    MouseArea {
        anchors.fill: parent
        onPressed: rest.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: event => scroll.wheel(event)
    }

    component Row: MixerRow {
        width: root.width - root.rightMargin
        height: root.heightOf(this)
        scrollX: root.scrollX
        labelWidth: root.labelWidth
        pairWidth: root.pairWidth
        accent: root.accent
        wheelAdjusts: !scroll.wheeling
        badgeRoom: root.badgeRoom
        peakBoxes: root.peakBoxes
        onToggled: (x, y) => {
            guard.cover(this, x, y);
            root.toggleRow(row);
        }
        onRevealRequested: (x, y) => {
            guard.cover(this, x, y);
            revealed = !revealed;
        }
        // Nothing goes on with a strip that is another one now.
        onRearranging: {
            closeMenus();
            root.endDrags();
            root.endWheelRun();
            const pair = focusedPair();
            if (pair)
                root.letGo(pair);
            root.checkFocus();
        }
        onYChanged: root.checkFocus()
        onHeightChanged: root.checkFocus()
        onLetGo: pair => {
            root.endWheelRun();
            root.letGo(pair);
        }
        onReshaped: {
            closeMenus();
            root.endWheelRun();
        }
        onMenuRequested: (strip, x, y, part) => part === "output" ? outputMenu.openFor(strip, x, y) : menu.openFor(strip, x, y, part)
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
        Ridge {
            y: outputs.y - 2
            width: root.width
        }
    }

    // All that the wheel does until it rests, it does to one thing. If something else comes
    // under the pointer, it only scrolls from there on: the hand does not know.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            if (!scroll.wheeling)
                turning.restart();
            event.accepted = false; // it is for what is below
        }
    }
    Timer {
        id: turning
        interval: scroll.pause.interval
    }
    function endWheelRun() {
        if (!turning.running)
            return;
        turning.stop();
        scroll.hold();
    }

    ScrollHandle {
        id: horizontal
        x: root.labelWidth
        y: root.height - height - 1
        width: scroll.seenWidth
        orientation: Qt.Horizontal
        size: scroll.seenWidth / Math.max(root.contentWidth, 1)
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

    // After a click that moved the strips or closed the menu, the second one of a
    // double-click must not hit what is there now. Covers no more than the place
    // where a second click makes a double-click.
    MouseArea {
        id: guard
        readonly property int reach: Math.ceil(Application.styleHints.mouseDoubleClickDistance / Theme.zoom)
        width: 2 * reach + 1
        height: width
        visible: guarding.running
        function cover(item: Item, itemX: real, itemY: real) {
            const at = item.mapToItem(root, itemX, itemY);
            if (at.x < root.labelWidth) // the header is there still
                return;
            x = Math.round(at.x) - reach;
            y = Math.round(at.y) - reach;
            guarding.restart();
        }
        Timer {
            id: guarding
            interval: Application.styleHints.mouseDoubleClickInterval
        }
    }

    StripMenu {
        id: menu
        onUsed: (entry, x, y) => guard.cover(entry, x, y)
        onHideRequested: (row, pair, hidden) => Mixer.setPairHidden(row, pair, hidden)
        onRenameRequested: (row, channel) => root.stripOf(row, channel)?.editName()
    }

    OutputMenu {
        id: outputMenu
        objectName: "outputMenu"
        onUsed: (entry, x, y) => guard.cover(entry, x, y)
    }

    // --- Strips move and are used again for other channels. Nothing may stay
    // with a strip that is out of view, or go along to its next channel.

    // Has the focus when no control should.
    Item { id: rest }
    property var lastFocus: null // the last place in a strip: row, channel, control

    function letGo(pair: PairStrip) {
        closeMenus();
        const control = rows[pair.row].list.focus ? pair.focusedControl() : null;
        if (!control)
            return;
        lastFocus = placeOf(control);
        pair.cancelEdits();
        rest.focus = true;
    }
    // Whether at least half of a control can be seen. For one that is being
    // dragged, any part of it will do. While the matrix is shown nothing is visible, but
    // that ends nothing here.
    function inView(control: T.Control): bool {
        if (visible && !control.visible)
            return false;
        const at = control.mapToItem(root, 0, 0);
        const w = Math.min(at.x + control.width, labelWidth + scroll.seenWidth) - Math.max(at.x, labelWidth);
        const h = Math.min(at.y + control.height, viewHeight) - Math.max(at.y, 0);
        if ((control as Fader)?.dragging || (control as PanControl)?.dragging)
            return w > 0 && h > 0;
        return w >= control.width / 2 && h >= control.height / 2;
    }
    function dropHiddenFocus() {
        for (const row of rows) {
            const pair = row.expanded ? row.focusedPair() : null;
            if (pair && !inView(pair.focusedControl()))
                letGo(pair);
        }
    }
    // Once everything is in its new place. Keys do not wait for that, see below.
    function checkFocus() {
        if (!folding.running)
            Qt.callLater(settleFocus);
    }
    function settleFocus() {
        if (focusIsNew)
            revealFocus();
        dropHiddenFocus();
    }
    onViewWidthChanged: checkFocus()
    onViewHeightChanged: checkFocus()
    onLabelWidthChanged: checkFocus()
    onPairWidthChanged: checkFocus()
    // Comes before each key press. Whatever has moved the strips, and however far
    // they have got, a control out of view does not get the key.
    Keys.onShortcutOverride: event => {
        for (const row of rows)
            row.list.forceLayout();
        settleFocus();
        event.accepted = false;
    }
    onScrollXChanged: {
        closeMenus();
        endWheelRun();
        checkFocus();
    }
    onScrollYChanged: {
        closeMenus();
        endWheelRun();
        checkFocus();
    }
    onVisibleChanged: {
        if (!visible)
            return;
        scroll.hold();
        checkFocus();
    }
    onWidthChanged: closeMenus()
    onHeightChanged: closeMenus()
    onEnabledChanged: if (!enabled) closeMenus()
    Connections {
        target: Mixer
        function onSelectedPairChanged() {
            root.closeMenus();
            root.endWheelRun();
        }
        function onStripOutputsChanged() { root.endWheelRun(); }
        function onPerStripChanged() {
            root.closeMenus();
            root.endDrags();
            root.endWheelRun();
            root.checkFocus(); // the buttons of the outputs come or go
        }
        function onConnectedChanged() { closeMenus(); }
    }

    // --- Keyboard

    // The strip that an item is in, or null.
    function stripAround(item: Item): Strip {
        for (let i = item; i; i = i.parent)
            if (i instanceof Strip)
                return i as Strip;
        return null;
    }

    // Row, channel and control of an item in a strip, or of a link button: then it
    // is the control beside it. Or null.
    function placeOf(item: Item): var {
        const strip = stripAround(item);
        if (strip)
            for (let i = item; i !== strip; i = i.parent)
                if (strip.controls.includes(i))
                    return { row: strip.row, channel: strip.strip.channel, control: strip.controls.indexOf(i) };
        const pair = item instanceof LinkButton ? item.parent as PairStrip : null;
        return pair ? { row: pair.row, channel: 2 * pair.number, control: Strip.Level } : null;
    }

    // The strip that shows a channel, or null if it is not in view.
    function stripOf(row: int, channel: int): Strip {
        const pair = rows[row].list.itemAtIndex(rows[row].placeOf(channel)) as PairStrip;
        return pair ? pair.stripOf(channel & 1) : null;
    }

    // Focuses a control of the channel, by its place in Strip.controls, or the
    // nearest that this strip has.
    function focusControl(row: int, channel: int, control: int, direction = 0): bool {
        const target = rows[row];
        if (!target.expanded || channel < 0 || channel >= target.model.count)
            return false;
        channel = target.near(channel, direction);
        if (channel < 0)
            return false;
        scroll.reveal(target.placeOf(channel) * (pairWidth + Theme.pairGap), pairWidth, target.y + scrollY, target.height);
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

    readonly property Item focusItem: Window.activeFocusItem
    property bool focusIsNew: false
    onFocusItemChanged: {
        const place = placeOf(focusItem);
        if (place) {
            lastFocus = place;
            rows[place.row].visited = place.channel;
        }
        focusIsNew = true;
        Qt.callLater(revealFocus); // it does not know yet who gave it the focus
    }
    // Brings it into view, if it came by keyboard or is a field to type in.
    function revealFocus() {
        focusIsNew = false;
        if (!(focusItem as T.Control)?.visualFocus && !(focusItem instanceof TextInput))
            return;
        const place = placeOf(focusItem);
        const row = place ? rows[place.row] : focusItem.parent as MixerRow; // a row's header
        if (!row)
            return;
        // A header is beside the strips, wherever those are scrolled to.
        const x = place ? row.placeOf(place.channel) * (pairWidth + Theme.pairGap) : scrollX;
        scroll.reveal(x, place ? pairWidth : 0, row.y + scrollY, row.height);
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
                menu.openFor(strip, strip.width / 2, 24, strip.partOf(focusItem));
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
            focusControl(strip.row, channel + (horizontal > 0 && strip.stereo ? 2 : horizontal), at, horizontal);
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
        if (lastFocus && focusControl(lastFocus.row, lastFocus.channel, lastFocus.control))
            return;
        for (let row = 0; row < rows.length; ++row)
            if (focusControl(row, 0, Strip.Fader))
                return;
    }
}
