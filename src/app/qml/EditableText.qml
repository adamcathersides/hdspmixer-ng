// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A text that turns into a field on edit(). Enter or leaving it commits, Escape
// does not.
T.Control {
    id: root

    property string text
    property alias color: label.color
    property alias bold: label.isBold
    property color accent: Theme.ink
    property int maximumLength: 64
    property bool editing: false
    property string tip
    readonly property alias truncated: label.truncated
    signal committed(string text)
    signal pressed(var mouse)
    signal doubleClicked

    function edit() {
        if (!enabled)
            return;
        Tips.hide(root);
        editing = true;
    }
    function cancel() {
        editing = false;
    }
    function finish(keepFocus: bool) {
        if (!editing)
            return;
        const typed = (loader.item as Field).text;
        editing = false; // first, because it takes the focus away
        if (keepFocus)
            forceActiveFocus(Qt.TabFocusReason);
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
        anchors.fill: parent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideMiddle // "Phones 1 L" and "Phones 1 R" differ at the end
        font.weight: isBold ? Font.DemiBold : Font.Medium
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
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.ink
            selectionColor: root.accent
            selectedTextColor: Theme.well
            selectByMouse: true
            maximumLength: root.maximumLength
            font: label.font
            text: root.text
            Accessible.name: root.Accessible.name
            Component.onCompleted: {
                selectAll();
                forceActiveFocus(Qt.OtherFocusReason);
            }
            onAccepted: root.finish(true)
            onActiveFocusChanged: if (!activeFocus) root.finish(false)
            Keys.onEscapePressed: {
                root.cancel();
                root.forceActiveFocus(Qt.TabFocusReason);
            }
        }
    }

    FocusRing {
        accent: root.accent
        visible: root.visualFocus && !root.editing
    }
}
