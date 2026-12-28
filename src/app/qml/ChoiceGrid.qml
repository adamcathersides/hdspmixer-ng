// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// One of several values, for more than fit side by side; see ChoiceRow. The value is the
// place in the list.
Column {
    id: root

    property string title
    property string name // the buttons are called "<name>=<place>"
    property int value: -1
    property list<string> options
    property int columns: 3
    property color accent: Theme.ink
    readonly property Item current: buttons.count > 0 ? buttons.itemAt(value) : null
    signal chosen(int value)

    function step(by: int) {
        for (let i = 0; i < buttons.count; ++i) {
            const from = buttons.itemAt(i), to = buttons.itemAt(i + by) as ToggleButton;
            if (from.activeFocus && to) {
                to.forceActiveFocus(Qt.TabFocusReason);
                return;
            }
        }
    }

    spacing: 4

    Label {
        color: Theme.dim
        text: root.title
    }
    Rectangle {
        width: parent.width
        height: grid.height + (Theme.bevel ? 0 : 6)
        radius: 6
        color: Theme.bevel ? "transparent" : Theme.well

        Grid {
            id: grid
            x: Theme.bevel ? 0 : 3
            y: x
            width: parent.width - 2 * x
            columns: root.columns
            spacing: Theme.bevel ? 4 : 2
            Keys.onLeftPressed: root.step(-1)
            Keys.onRightPressed: root.step(1)
            Keys.onUpPressed: root.step(-root.columns)
            Keys.onDownPressed: root.step(root.columns)

            Repeater {
                id: buttons
                model: root.options
                ToggleButton {
                    required property string modelData
                    required property int index
                    objectName: root.name + "=" + index
                    width: Math.floor((grid.width - (root.columns - 1) * grid.spacing) / root.columns)
                    height: 26
                    accent: root.accent
                    plain: !Theme.bevel
                    on: root.value === index
                    focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
                    text: modelData
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: root.title + ": " + text
                    // The arrows only go there: some choices interrupt the audio.
                    onActivated: root.chosen(index)
                }
            }
        }
    }
}
