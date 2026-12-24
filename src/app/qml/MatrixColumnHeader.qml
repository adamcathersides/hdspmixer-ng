// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The name of an output, upright above its column. A click selects its mix.
Rectangle {
    id: root

    required property int index
    property bool hot: false // the pointer or the keyboard is in this column
    readonly property bool selected: Mixer.selectedPair === index >> 1
    readonly property bool linked: output.linked
    readonly property color hue: Theme.hue(index >> 1)
    readonly property alias text: name.text
    readonly property alias truncated: name.truncated
    readonly property real wanted: name.implicitWidth + 2 * padding + bar.height // height for the whole name
    readonly property int padding: 7
    signal pressed

    color: Theme.plate ? (selected ? hue : hot ? Theme.plate.hot : Theme.plate.ground)
         : selected ? Qt.tint(Theme.ground, Qt.alpha(hue, hot ? Theme.selectedHotTint : Theme.selectedTint)) : hot ? Theme.raised : Theme.ground
    Accessible.role: Accessible.RadioButton
    Accessible.name: qsTr("Select the mix to %1").arg(text)
    Accessible.checkable: true
    Accessible.checked: selected
    Accessible.onPressAction: Mixer.selectedPair = index >> 1

    StripData {
        id: output
        model: Mixer.outputs
        channel: root.index
    }
    Label {
        id: name
        // It is turned about its middle.
        x: (parent.width - width) / 2
        y: parent.height - bar.height - root.padding - (width + height) / 2
        width: Math.min(implicitWidth, parent.height - bar.height - 2 * root.padding)
        rotation: -90
        elide: Text.ElideMiddle // names often differ at the end
        text: output.name
        font.weight: root.selected ? Theme.strongWeight : Font.Medium
        color: Theme.plate?.ink ?? Theme.ink
    }
    Rectangle {
        id: bar
        y: parent.height - height
        width: parent.width
        height: 3
        color: root.hue
        opacity: root.selected || root.hot ? 1 : 0.6
    }
    GroupMark { strip: output }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onPressed: {
            root.pressed();
            Mixer.selectedPair = root.index >> 1;
        }
        onContainsMouseChanged: containsMouse ? Tips.show(root, name.truncated ? root.text + "\n" + tip : tip) : Tips.hide(root)
        readonly property string tip: root.selected ? qsTr("This mix is displayed in the mixer") : qsTr("Display this mix in the mixer")
    }
}
