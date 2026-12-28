// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// One of several values, side by side. Left and right go through them. It shows value,
// and leaves it to the owner to change that.
Column {
    id: root

    property string title
    property string name // the buttons are called "<name>=<value>"
    property var value
    property list<var> options // value, text, perhaps tip
    property color accent: Theme.ink
    readonly property int at: options.findIndex(option => option.value === value)
    readonly property Item current: buttons.count > 0 ? buttons.itemAt(at) : null // the button of value
    signal chosen(var value)

    function step(by: int) {
        const to = buttons.itemAt(at + by) as ToggleButton;
        if (!to)
            return;
        to.forceActiveFocus(Qt.TabFocusReason);
        to.activated();
    }

    spacing: 4

    Label {
        color: Theme.dim
        text: root.title
    }
    Rectangle {
        width: parent.width
        height: Theme.bevel ? 28 : 32
        radius: 6
        color: Theme.bevel ? "transparent" : Theme.well

        RowLayout {
            anchors.fill: parent
            anchors.margins: Theme.bevel ? 0 : 3
            spacing: Theme.bevel ? 4 : 2
            Keys.onLeftPressed: root.step(-1)
            Keys.onRightPressed: root.step(1)

            Repeater {
                id: buttons
                model: root.options
                ToggleButton {
                    required property var modelData
                    objectName: root.name + "=" + modelData.value
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    accent: root.accent
                    plain: !Theme.bevel
                    on: root.value === modelData.value
                    focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
                    text: modelData.text
                    tip: modelData.tip ?? ""
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: root.title + ": " + text
                    onActivated: root.chosen(modelData.value)
                }
            }
        }
    }
}
