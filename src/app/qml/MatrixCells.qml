// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The part of the matrix's cells that is in view, and all that the mouse and the
// keyboard do to them. Whatever takes a while remembers the cell it began with.
T.Control {
    id: root

    required property Scroller scroll
    property alias matrix: matrix
    readonly property bool dragging: drag.dragging
    readonly property bool editing: field.editing

    // The cell that the keyboard acts on. Rows count through inputs and playbacks.
    property int focusRow: 0
    property int focusColumn: 0
    property int focusInputs: 0 // how many of the rows were inputs then
    property bool revealing: false // a key did only that, and may still be down

    // The one that everything else on the screen is about, or -1: that of a gesture,
    // or else wherever the user was last, with the pointer or the keyboard.
    readonly property var shown: drag.busy && drag.row >= 0 ? [drag.row, drag.column]
        : editing ? [field.row, field.column]
        : matrix.hoverRow >= 0 && !(byKeyboard && activeFocus) ? [matrix.hoverRow, matrix.hoverColumn]
        : activeFocus ? [focusRow, focusColumn] : [-1, -1]
    readonly property int shownRow: shown[0]
    readonly property int shownColumn: shown[1]
    property bool byKeyboard: false

    // What it says about a cell that could not get the level it was given.
    property string limitText
    property int limitRow: -1
    property int limitColumn: -1

    // --- Cells

    property int revision: 0 // of all levels
    Connections {
        target: Mixer
        function onCellsChanged() { ++root.revision; }
        function onConnectedChanged() { root.letGo(); }
    }
    function stripRow(row: int): int {
        return row < matrix.inputRows ? 0 : 1;
    }
    function channel(row: int): int {
        return row < matrix.inputRows ? row : row - matrix.inputRows;
    }
    // Exactly 0 if it is off.
    function level(row: int, column: int): real {
        // The revision is part of the condition, because a mere mention is compiled away.
        const gain = revision < 0 || row < 0 ? 0 : Mixer.cell(stripRow(row), channel(row), column);
        return matrix.isOn(gain) ? gain : 0;
    }
    // The only way to a level from here. What comes of it is up to the client.
    function setLevel(row: int, column: int, gain: real) {
        if (!enabled || !Mixer.connected || row < 0 || row >= matrix.rows || column < 0 || column >= matrix.columns)
            return;
        Mixer.setCell(stripRow(row), channel(row), column, gain);
        const now = Mixer.cell(stripRow(row), channel(row), column);
        if (now < gain - 1e-6)
            showLimit(row, column, now);
        else
            hideLimit();
    }
    function step(row: int, column: int, db: real) {
        const position = Levels.toPosition(level(row, column), 2);
        setLevel(row, column, Levels.fromPosition(Levels.step(position, db, 2), 2));
    }
    function toggle(row: int, column: int) {
        setLevel(row, column, level(row, column) > 0 ? 0 : 1);
    }

    // A cell's knob is that of its send, whose fader is in the mixer.
    function openMenu(row: int, column: int) {
        if (row < 0 || column < 0)
            return;
        Tips.hideAny();
        learnt.model = stripRow(row) === 0 ? Mixer.inputs : Mixer.playbacks;
        learnt.channel = channel(row);
        const path = ch => (stripRow(row) === 0 ? "/input/" : "/playback/") + (ch + 1) + "/send/" + ((column >> 1) + 1) + "/level";
        const first = learnt.linked ? learnt.channel & ~1 : learnt.channel;
        menu.show(matrix, matrix.columnX(column) + matrix.cellSize.width / 2, matrix.rowY(row) + matrix.cellSize.height / 2,
                  path(first), qsTr("Learn MIDI for the fader"), learnt.linked ? path(first + 1) : "");
    }
    StripData { id: learnt }
    readonly property alias menu: menu
    LearnMenu {
        id: menu
        onUsed: (entry, x, y) => guard.cover(entry.mapToItem(matrix, x, y))
    }

    function showLimit(row: int, column: int, now: real) {
        limitRow = row;
        limitColumn = column;
        limitText = matrix.isOn(now) ? qsTr("Limited to %1 dB: L/R sum maximum +6 dB").arg(Levels.text(now))
                                     : qsTr("No headroom: L/R sum maximum +6 dB");
        Tips.showNow(limitMark, limitText);
        limitTimer.restart();
    }
    function hideLimit() {
        limitTimer.stop();
        limitText = "";
        Tips.hide(limitMark);
    }
    Timer {
        id: limitTimer
        interval: 2500
        onTriggered: root.hideLimit()
    }

    // --- Which are in view

    // At least half of it.
    function inView(row: int, column: int): bool {
        const x = matrix.columnX(column) - scroll.x, y = matrix.rowY(row) - scroll.y;
        const w = matrix.cellSize.width, h = matrix.cellSize.height;
        return Math.min(x + w, width, scroll.seenWidth) - Math.max(x, 0) >= w / 2 && Math.min(y + h, height) - Math.max(y, 0) >= h / 2;
    }
    function reveal(row: int, column: int) {
        scroll.reveal(matrix.columnX(column), matrix.cellSize.width, matrix.rowY(row), matrix.cellSize.height);
    }
    function moveFocus(down: int, right: int) {
        const row = matrix.nearRow(focusRow + down, down), column = matrix.nearColumn(focusColumn + right, right);
        if (row >= 0)
            focusRow = row;
        if (column >= 0)
            focusColumn = column;
        reveal(focusRow, focusColumn);
    }
    // Something else is in view, or in another place: what was begun there ends.
    function letGo() {
        menu.close();
        field.cancel();
        endDrag();
    }
    function endDrag() {
        drag.cancel();
        hideLimit();
        endWheelRun();
    }
    function checkField() {
        if (editing && !inView(field.row, field.column))
            field.cancel();
    }
    Connections {
        target: root.scroll
        function onXChanged() { root.checkField(); }
        function onYChanged() { root.checkField(); }
        function onSeenWidthChanged() { root.checkField(); }
    }
    onWidthChanged: checkField()
    onHeightChanged: checkField()
    onEnabledChanged: if (!enabled) letGo()
    onVisibleChanged: if (!visible) letGo()

    // --- Wheel. All that it does until it rests, it does to one thing: the cell it
    // began on, if that was on, or else the scroll position. After scrolling, the
    // pointer has to move before the wheel is about a cell again.

    property int wheelRow: -1
    property int wheelColumn: -1
    property var scrolledAt: null // where the pointer was then, in the window
    Timer {
        id: wheeling
        interval: root.scroll.pause.interval
    }
    function wheel(event: WheelEvent, area: Item) {
        const turn = event.angleDelta, updown = Math.abs(turn.y) > Math.abs(turn.x);
        if (drag.busy || turn.x === 0 && turn.y === 0 && event.pixelDelta.x === 0 && event.pixelDelta.y === 0)
            return;
        const scene = area.mapToItem(null, event.x, event.y), p = area.mapToItem(matrix, event.x, event.y);
        const inside = contains(area.mapToItem(this, event.x, event.y));
        const row = inside ? matrix.rowAt(p.y) : -1, column = inside ? matrix.columnAt(p.x) : -1;
        forgetScroll(scene);
        if (!wheeling.running) {
            if (scroll.wheeling || scrolledAt || editing || !updown || row < 0 || column < 0 || level(row, column) === 0) {
                scrolledAt = scene;
                scroll.wheel(event);
                return;
            }
            wheelRow = row;
            wheelColumn = column;
        }
        wheeling.restart();
        if (updown && row === wheelRow && column === wheelColumn)
            step(row, column, drag.notches(event) * (event.modifiers & Qt.ShiftModifier ? 0.1 : 0.5));
    }
    // The hand does not know: until it rests, the wheel only scrolls.
    function endWheelRun() {
        if (!wheeling.running)
            return;
        wheeling.stop();
        scroll.hold();
    }
    function forgetScroll(now: point) {
        if (scrolledAt && Math.hypot(now.x - scrolledAt.x, now.y - scrolledAt.y) > 4)
            scrolledAt = null;
    }

    HoverHandler {
        id: pointer
        property point last
        onHoveredChanged: if (!hovered) root.scrolledAt = null
        onPointChanged: {
            const now = point.scenePosition;
            if (now.x === last.x && now.y === last.y)
                return; // only the cells have moved
            last = now;
            root.byKeyboard = false;
            root.forgetScroll(now);
        }
    }

    // --- Keyboard

    focusPolicy: Qt.StrongFocus
    onActiveFocusChanged: {
        if (activeFocus && visualFocus) {
            byKeyboard = true;
            Qt.callLater(() => { if (activeFocus && !editing) reveal(focusRow, focusColumn); });
        }
    }
    Keys.onPressed: event => {
        const key = event.key, back = key === Qt.Key_Backtab;
        if (drag.busy) {
            if (key === Qt.Key_Escape)
                drag.takeBack();
            event.accepted = true; // one thing at a time
            return;
        }
        if (editing) {
            if (key === Qt.Key_Tab || back) {
                field.finish(true);
                moveFocus(0, back ? -1 : 1);
                event.accepted = true;
            }
            return;
        }
        if (key === Qt.Key_Menu || key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
            if (matrix.rows > 0) {
                reveal(focusRow, focusColumn);
                openMenu(focusRow, focusColumn);
            }
            event.accepted = true;
            return;
        }
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier) || matrix.rows === 0)
            return;
        const down = (key === Qt.Key_Down) - (key === Qt.Key_Up);
        const right = (key === Qt.Key_Right) - (key === Qt.Key_Left);
        const typed = /^[0-9+\u2212-]$/.test(event.text);
        const enter = key === Qt.Key_Return || key === Qt.Key_Enter;
        if (!down && !right && !typed && !enter && ![Qt.Key_Delete, Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_F2].includes(key))
            return;
        event.accepted = true;
        if (revealing && event.isAutoRepeat)
            return;
        revealing = false;
        byKeyboard = true;
        focusReason = Qt.TabFocusReason;
        if (down || right)
            moveFocus(down, right);
        else if (!inView(focusRow, focusColumn)) {
            reveal(focusRow, focusColumn); // nobody sees what a key would do there
            revealing = true;
        } else if (typed)
            field.begin(event.text);
        else if (key === Qt.Key_F2)
            field.begin("");
        else if (key === Qt.Key_Delete)
            setLevel(focusRow, focusColumn, 0);
        else if (!enter)
            step(focusRow, focusColumn, key === Qt.Key_PageUp ? 3 : -3);
        else if (!event.isAutoRepeat)
            toggle(focusRow, focusColumn);
    }

    // For screen readers, as with Fader.
    property string focusName
    readonly property real focusLevel: level(focusRow, focusColumn)
    readonly property real value: Levels.toPosition(focusLevel, 2)
    readonly property real minimumValue: 0
    readonly property real maximumValue: 1
    function describe(gain: real): string {
        return gain > 0 ? qsTr("%1 dB").arg(Levels.text(gain)) : qsTr("off");
    }
    function stepFocused(db: real) {
        if (!drag.busy && !editing && inView(focusRow, focusColumn))
            step(focusRow, focusColumn, db);
    }
    Accessible.role: Accessible.Slider
    Accessible.name: focusName
    Accessible.description: describe(focusLevel)
    Accessible.onIncreaseAction: stepFocused(0.5)
    Accessible.onDecreaseAction: stepFocused(-0.5)

    // --- What there is to see

    clip: true

    MatrixItem {
        id: matrix
        x: -Math.round(root.scroll.x)
        y: -Math.round(root.scroll.y)
        mixer: Mixer
        hues: Theme.hues
        colors: Theme.matrix
        zoom: Theme.zoom
        font: sample.font
        onLayoutChanged: {
            root.letGo();
            const before = root.focusInputs, playback = before > 0 && root.focusRow >= before;
            const first = playback ? inputRows : 0, count = playback ? rows - inputRows : inputRows;
            root.focusRow = first + Math.max(0, Math.min(root.focusRow - (playback ? before : 0), count - 1));
            root.focusInputs = inputRows;
            root.focusColumn = Math.max(0, Math.min(root.focusColumn, columns - 1));
            // Not on one that is hidden
            const shownNear = (near, at) => Math.max(0, near(at, 1) >= 0 ? near(at, 1) : near(at, -1));
            root.focusRow = shownNear((at, step) => matrix.nearRow(at, step), root.focusRow);
            root.focusColumn = shownNear((at, step) => matrix.nearColumn(at, step), root.focusColumn);
        }
        // The same drag would move other cells now.
        onLinksChanged: {
            drag.cancel();
            root.endWheelRun();
        }
        onCellPressed: (row, column) => {
            root.focusRow = row;
            root.focusColumn = column;
            root.hideLimit();
        }

        // What the crosshair passes on its way from the headers
        Rectangle {
            y: visible ? matrix.rowY(root.shownRow) : 0
            width: visible ? matrix.columnX(root.shownColumn) : 0
            height: matrix.cellSize.height
            visible: root.shownRow >= 0
            color: Theme.crosshair
        }
        Rectangle {
            x: visible ? matrix.columnX(root.shownColumn) : 0
            width: matrix.cellSize.width
            height: visible ? matrix.rowY(root.shownRow) : 0
            visible: root.shownRow >= 0
            color: Theme.crosshair
        }

        component Mark: Rectangle {
            property int row
            property int column
            // The size is there to be noticed when it changes.
            x: matrix.cellSize.width > 0 && matrix.shownColumns > 0 ? matrix.columnX(column) : 0
            y: matrix.rows > 0 ? matrix.rowY(row) : 0
            width: matrix.cellSize.width
            height: matrix.cellSize.height
            color: "transparent"
            border.width: 2
        }
        Mark {
            visible: root.shownRow >= 0
            row: root.shownRow
            column: root.shownColumn
            border.color: Theme.ink
        }
        Mark {
            visible: root.activeFocus && !root.editing
            row: root.focusRow
            column: root.focusColumn
            color: "transparent"
            border.color: "transparent"
            FocusRing { accent: Theme.ink }
        }
        Mark {
            id: limitMark
            visible: root.limitText !== ""
            row: root.limitRow
            column: root.limitColumn
            border.color: Theme.solo
        }

        DragArea {
            id: drag
            property int row: -1 // where it was pressed
            property int column: -1
            property bool wasOn: false
            property var before // the send, once it was moved
            property string held // its path

            function takeBack() {
                if (dragging && before)
                    Mixer.restoreSend(before);
                root.hideLimit();
                cancel();
            }

            anchors.fill: parent
            cursorShape: dragging ? Qt.SizeVerCursor : matrix.hoverRow >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
            control: root
            vertical: true
            threshold: 4
            wheelAdjusts: false // see root.wheel
            travel: 200 // about that of a fader, whose curve it has
            value: Levels.toPosition(root.level(row, column), 2)
            onTouched: (x, y) => {
                row = matrix.rowAt(y);
                column = matrix.columnAt(x);
                if (row < 0 || column < 0) {
                    row = column = -1;
                    return;
                }
                wasOn = root.level(row, column) > 0;
                matrix.cellPressed(row, column);
            }
            onTapped: (x, y) => {
                // The same cell, as it was when the button went down
                if (row >= 0 && matrix.rowAt(y) === row && matrix.columnAt(x) === column && root.level(row, column) > 0 === wasOn)
                    root.toggle(row, column);
            }
            onStarted: {
                if (row < 0) {
                    cancel();
                    return;
                }
                before = undefined;
                held = "/" + (root.stripRow(row) === 0 ? "input" : "playback") + "/" + (root.channel(row) + 1) + "/send/" + ((column >> 1) + 1);
                Mixer.beginEdit(held + "/level");
                Mixer.beginEdit(held + "/pan");
            }
            onMoved: value => {
                if (!before)
                    before = Mixer.savedSend(root.stripRow(row), root.channel(row), column);
                root.setLevel(row, column, Levels.fromPosition(value, 2));
            }
            onFinished: {
                if (held === "")
                    return;
                Mixer.endEdit(held + "/level");
                Mixer.endEdit(held + "/pan");
                held = "";
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            enabled: !drag.busy && !field.editing
            onPressed: event => {
                const row = matrix.rowAt(event.y), column = matrix.columnAt(event.x);
                if (row < 0 || column < 0)
                    return;
                root.forceActiveFocus(Qt.MouseFocusReason);
                matrix.cellPressed(row, column);
                root.openMenu(row, column);
            }
        }

        // The click that ends typing does nothing else, nor does the second one of a
        // double-click, in whose place this stays for a moment.
        MouseArea {
            id: guard
            readonly property int reach: Math.ceil(Application.styleHints.mouseDoubleClickDistance / Theme.zoom)
            property point at
            function cover(where: point) {
                at = where;
                guarding.restart();
            }
            x: field.editing ? 0 : at.x - reach
            y: field.editing ? 0 : at.y - reach
            width: field.editing ? parent.width : 2 * reach + 1
            height: field.editing ? parent.height : 2 * reach + 1
            visible: field.editing || guarding.running
            onPressed: event => {
                if (!field.editing)
                    return;
                cover(Qt.point(event.x, event.y));
                root.forceActiveFocus(Qt.MouseFocusReason);
            }
            Timer {
                id: guarding
                interval: Application.styleHints.mouseDoubleClickInterval
            }
        }

        LevelField {
            id: field
            property int row: 0 // of the level that is being typed
            property int column: 0
            function begin(typed: string) {
                row = root.focusRow;
                column = root.focusColumn;
                level = root.level(row, column);
                root.hideLimit();
                edit(typed);
            }
            x: matrix.columnX(column) + (matrix.cellSize.width - width) / 2
            y: matrix.rowY(row)
            // Out of the way of the mouse while there is nothing to type
            width: editing ? Math.max(matrix.cellSize.width, 46) : 0
            height: editing ? matrix.cellSize.height : 0
            opacity: editing ? 1 : 0
            focusPolicy: Qt.NoFocus
            home: root
            accent: Theme.hue(column >> 1)
            Accessible.name: root.focusName
            onEdited: level => root.setLevel(row, column, level)
            // What was typed for one channel is not for two, nor the other way round.
            StripData {
                model: root.stripRow(field.row) === 0 ? Mixer.inputs : Mixer.playbacks
                channel: root.channel(field.row)
                onLinkedChanged: field.cancel()
            }
        }
    }

    // The font of the levels, with digits of equal width
    Label {
        id: sample
        visible: false
        font.pixelSize: Theme.fontSize - 1
        font.weight: Theme.strongWeight
    }
}
