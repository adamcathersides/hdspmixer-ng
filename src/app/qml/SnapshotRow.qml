// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// One slot for a snapshot: a click recalls it, or stores there if it is empty. What
// would lose a mix is asked first, in the row itself.
T.AbstractButton {
    id: root

    required property int index
    required property string name
    required property bool filled // for the present sample rate
    required property bool active
    required property bool modified
    property color accent: Theme.ink
    property string question // "store", "clear", or empty
    readonly property bool asking: question !== ""
    property bool renaming: false
    signal menuRequested(real x, real y)
    signal stepped(int by) // to another row
    signal recalling // right after this
    signal grown
    signal answered(Item button, real x, real y) // where it was clicked, before the rows move

    function recall() {
        if (!filled)
            return;
        recalling();
        Mixer.recallSnapshot(index);
    }
    function store() {
        filled ? ask("store") : Mixer.storeSnapshot(index);
    }
    function rename() {
        dismiss();
        renaming = true;
    }
    function ask(what: string) {
        question = what;
        grown();
        cancelButton.forceActiveFocus(Qt.OtherFocusReason);
    }
    function dismiss() {
        if (!asking)
            return;
        const reason = (Window.activeFocusItem as T.Control)?.focusReason ?? Qt.OtherFocusReason;
        const inside = has(Window.activeFocusItem);
        question = "";
        if (inside && visible && enabled)
            forceActiveFocus(reason);
    }
    function confirm() {
        const what = question;
        dismiss();
        what === "store" ? Mixer.storeSnapshot(index) : Mixer.clearSnapshot(index);
    }
    function has(item: Item): bool {
        for (let i = item; i; i = i.parent)
            if (i === root)
                return true;
        return false;
    }
    // The question is about more than the name, so it must not be all name.
    function shortened(text: string): string {
        const letters = Array.from(text);
        return letters.length > 24 ? letters.slice(0, 22).join("").trim() + "\u2026" : text;
    }

    // It is about what was there when it was asked.
    onFilledChanged: if (!filled && question === "store") dismiss()
    onVisibleChanged: if (!visible) dismiss()
    onEnabledChanged: if (!enabled) dismiss()
    Connections {
        target: Mixer
        function onSampleSpeedChanged() { root.dismiss(); }
    }
    readonly property Item focusItem: Window.activeFocusItem
    onFocusItemChanged: if (asking && Window.active && focusItem && !has(focusItem)) dismiss()

    implicitHeight: asking ? asked.height + 14 : Theme.snapshotHeight
    hoverEnabled: true // some platforms have it off
    focusPolicy: Qt.StrongFocus
    text: name
    onPressed: Tips.hide(root)
    onClicked: if (!asking) filled ? recall() : Mixer.storeSnapshot(index)
    Keys.onPressed: event => {
        if (!activeFocus || asking) {
            if (asking && event.key === Qt.Key_Escape) {
                dismiss();
                event.accepted = true;
            }
            return;
        }
        switch (event.key) {
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (!event.isAutoRepeat)
                click();
            break;
        case Qt.Key_Space: // the one that answered the question may still be down
            event.accepted = event.isAutoRepeat;
            return;
        case Qt.Key_F2: rename(); break;
        case Qt.Key_Up: stepped(-1); break;
        case Qt.Key_Down: stepped(1); break;
        case Qt.Key_F10:
            if (!(event.modifiers & Qt.ShiftModifier))
                return;
            menuRequested(24, Theme.snapshotHeight);
            break;
        case Qt.Key_Menu: menuRequested(24, Theme.snapshotHeight); break;
        default: return;
        }
        event.accepted = true;
    }
    Shortcut {
        sequence: "Ctrl+" + (root.index + 1)
        autoRepeat: false
        enabled: root.enabled
        onActivated: root.recall()
    }

    readonly property string tip: filled ? qsTr("Recall (Ctrl+%1). Right-click for options.").arg(index + 1)
                                         : qsTr("Store the current mix. Right-click for options.")
    onHoveredChanged: hovered && !asking && !renaming ? Tips.show(root, label.truncated ? name + "\n" + tip : tip) : Tips.hide(root)
    readonly property string condition: !filled ? qsTr("Empty") : !active ? "" : modified ? qsTr("Active, edited") : qsTr("Active")
    Accessible.name: qsTr("Snapshot %1: %2").arg(index + 1).arg(name)
    Accessible.description: condition

    component Answer: ToggleButton {
        implicitWidth: (asked.width - 6) / 2
        implicitHeight: 24
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.checkable: false
        // Comes before activated, which moves the rows.
        onPressedChanged: if (pressed) root.answered(this, pressX, pressY)
    }

    // With raised edges, only the number is a button.
    background: ButtonGround {
        outlined: false
        raised: root.asking
        ground: Theme.bevel && !root.asking ? "transparent"
             : root.asking ? Theme.raised
             : root.active ? Qt.tint(Theme.raised, Qt.alpha(root.accent, root.hovered ? Theme.selectedHotTint : Theme.selectedTint))
             : root.hovered ? Theme.hovered : root.filled ? Theme.raised : "transparent"
        Rectangle {
            width: 3
            height: parent.height
            radius: 1.5
            color: root.accent
            visible: root.active && !Theme.bevel
        }
        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }

    contentItem: Item {
        Item {
            width: parent.width
            height: Theme.snapshotHeight
            visible: !root.asking

            Loader {
                y: 1
                width: 24
                height: parent.height - 3
                active: Theme.bevel !== null
                sourceComponent: ButtonGround {
                    lit: root.active
                    ground: root.active ? Theme.groupOn : root.hovered ? Theme.hovered : Theme.raised
                }
            }
            Label {
                objectName: "number"
                x: Theme.bevel ? Math.round((24 - width) / 2) : 11
                anchors.verticalCenter: parent.verticalCenter
                text: root.index + 1
                font.pixelSize: Theme.controlFontSize
                color: Theme.bevel && root.active ? Theme.groupInk : root.active || Theme.bevel && root.filled ? Theme.ink : Theme.faint
            }
            Label {
                id: label
                objectName: "name"
                x: Theme.bevel ? 33 : 28
                width: (remark.text !== "" ? remark.x : hint.visible ? hint.x : parent.width) - x - 8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: root.name
                font.weight: root.active ? Theme.strongWeight : Font.Medium
                color: root.filled ? Theme.ink : Theme.faint
                visible: !root.renaming
            }
            Label {
                id: remark
                objectName: "state"
                x: parent.width - width - 8
                anchors.verticalCenter: parent.verticalCenter
                text: root.active && root.modified ? qsTr("edited") : ""
                font.pixelSize: Theme.sectionFontSize
                color: Theme.bevel ? Theme.warning : Theme.dim
                visible: !root.renaming
            }
            Label {
                id: hint
                x: parent.width - width - 8
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Store")
                font.pixelSize: Theme.sectionFontSize
                color: Theme.dim
                visible: !root.filled && !root.renaming && (root.hovered || root.visualFocus)
            }
            Loader {
                x: Theme.bevel ? 27 : 22
                width: parent.width - x - 4
                height: parent.height
                active: root.renaming
                sourceComponent: EditableText {
                    accent: root.accent
                    text: root.name
                    alignment: Text.AlignLeft
                    home: root
                    Accessible.name: qsTr("Name of snapshot %1").arg(root.index + 1)
                    onCommitted: typed => Mixer.renameSnapshot(root.index, typed)
                    // Later, because it still has something to say.
                    onEditingChanged: if (!editing) Qt.callLater(() => root.renaming = false)
                    Component.onCompleted: edit()
                }
            }
        }

        Column {
            id: asked
            x: 11
            y: 7
            width: parent.width - 2 * x
            spacing: 8
            visible: root.asking

            Label {
                objectName: "question"
                width: parent.width
                wrapMode: Text.Wrap
                text: root.question === "clear" ? qsTr("Clear %1 for all sample rates?").arg(root.shortened(root.name))
                                                : qsTr("Replace %1?").arg(root.shortened(root.name))
            }
            Row {
                spacing: 6

                Answer {
                    objectName: "confirm"
                    text: root.question === "clear" ? qsTr("Clear") : qsTr("Replace")
                    on: true
                    onColor: Theme.monitorOn
                    onTextColor: Theme.monitorInk
                    onActivated: root.confirm()
                }
                Answer {
                    id: cancelButton
                    objectName: "cancel"
                    text: qsTr("Cancel")
                    onColor: Theme.popup
                    onTextColor: Theme.ink
                    on: true
                    onActivated: root.dismiss()
                }
            }
        }
    }

    // On top. It lets the left button through.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        enabled: !root.asking && !root.renaming
        onPressed: event => {
            Tips.hideAny();
            root.forceActiveFocus(Qt.MouseFocusReason);
            root.menuRequested(event.x, event.y);
        }
    }
}
