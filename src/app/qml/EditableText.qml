// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A text that turns into a field on edit(). Enter, or going to something else in
// the window, commits what was typed, also if it is what was there before.
// Escape does not, nor does anything that takes the field away. While another
// window has the focus, the field waits.
T.Control {
    id: root

    property string text
    property alias color: label.color
    property alias bold: label.isBold
    property color accent: Theme.ink
    property alias textSize: label.font.pixelSize
    property int maximumLength: 64
    property int alignment: Text.AlignHCenter
    property bool editing: false
    property string tip
    property string initial // what it was when the field appeared
    property bool touched: false // whether the user has typed anything
    property string typedFirst // the key that made it appear, instead of that
    property T.Control home: root // gets the focus back from the keyboard
    readonly property alias truncated: label.truncated
    property real squeeze: 1 // of the letters' width
    // The field is in a focus scope of its own.
    readonly property bool holdsFocus: focus || loader.focus
    signal committed(string text)
    signal pressed(var mouse)
    signal doubleClicked

    // Begins with the whole text selected, or with a key that was typed already.
    function edit(typed) {
        if (!enabled || !visible || editing)
            return;
        typedFirst = typed ?? "";
        touched = typedFirst !== "";
        Tips.hide(root);
        initial = text;
        editing = true;
    }
    function cancel() {
        if (!editing)
            return;
        const focused = loader.focus;
        editing = false;
        if (focused)
            home.focus = true; // which the field had
    }
    // Asked while a part of the window is being hidden or disabled, from the top
    // down: that may not have reached this item yet.
    function usable(): bool {
        for (let item = root; item; item = item.parent)
            if (!item.visible || !item.enabled)
                return false;
        return true;
    }
    function finish(keepFocus: bool) {
        if (!editing)
            return;
        const typed = (loader.item as Field).text;
        editing = false; // first, because it takes the focus away
        if (keepFocus)
            home.forceActiveFocus(Qt.TabFocusReason);
        // The same text on purpose counts too: the real one may be another by now.
        if (touched)
            committed(typed);
    }

    implicitHeight: 17
    focusPolicy: Qt.StrongFocus
    onEnabledChanged: if (!enabled) cancel()
    onVisibleChanged: if (!visible) cancel()

    Keys.onReturnPressed: event => editing ? event.accepted = false : edit()
    Keys.onEnterPressed: event => editing ? event.accepted = false : edit()
    Keys.onPressed: event => {
        if (editing) // the arrows stay in the field
            event.accepted = event.key !== Qt.Key_Tab && event.key !== Qt.Key_Backtab;
        else if (event.key === Qt.Key_F2) {
            edit();
            event.accepted = true;
        }
    }

    Label {
        id: label
        property bool isBold: false
        width: parent.width / root.squeeze
        height: parent.height
        transform: Scale { xScale: root.squeeze }
        horizontalAlignment: root.alignment
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideMiddle // "Phones 1 L" and "Phones 1 R" differ at the end
        font.weight: isBold ? Theme.strongWeight : Font.Medium
        text: root.text
        visible: !root.editing
    }

    MouseArea {
        anchors.fill: parent
        enabled: !root.editing
        cursorShape: Qt.IBeamCursor
        onPressed: mouse => {
            root.forceActiveFocus(Qt.MouseFocusReason);
            root.focusReason = Qt.MouseFocusReason; // also if it had the focus
            root.pressed(mouse);
        }
        onDoubleClicked: root.doubleClicked()
    }

    HoverHandler {
        onHoveredChanged: hovered && !root.editing ? Tips.show(root, root.tip) : Tips.hide(root)
    }

    Loader {
        id: loader
        anchors.fill: parent
        active: root.editing
        sourceComponent: Field {}
    }

    component Field: Rectangle {
        property alias text: field.text
        color: Theme.well
        border.color: root.accent
        radius: 2

        TextInput {
            id: field
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            horizontalAlignment: root.alignment
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.ink
            selectionColor: root.accent
            selectedTextColor: Theme.accentInk
            selectByMouse: true
            maximumLength: root.maximumLength
            font: label.font
            Accessible.name: root.Accessible.name
            Component.onCompleted: {
                text = root.typedFirst || root.initial; // no binding: it is the user's now
                if (root.typedFirst === "")
                    selectAll();
                forceActiveFocus(Qt.OtherFocusReason);
                begun = true;
            }
            onTextEdited: root.touched = true
            onAccepted: root.finish(true)
            onActiveFocusChanged: if (!activeFocus && Window.active) leave()
            // The click that returns to the window may come before the window is
            // active: then this never had the active focus to lose.
            readonly property Item focusItem: Window.activeFocusItem
            property bool begun: false
            onFocusItemChanged: if (begun && focusItem && !activeFocus) leave()
            function leave() {
                if (root.usable())
                    root.finish(false);
                else
                    root.cancel();
            }
            Keys.onEscapePressed: {
                root.cancel();
                root.home.focusReason = Qt.TabFocusReason; // the key shows where it is
            }
        }
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus && !root.editing
    }
}
