// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The level of the output pair that is Main, for the mini window: one slider if the pair
// is linked, or else one for each channel.
Column {
    id: root

    property color accent: Theme.ink
    readonly property int pair: Mixer.mainPair

    width: parent?.width ?? 0
    spacing: 8

    StripData {
        id: first
        model: Mixer.outputs
        channel: 2 * Math.max(0, root.pair)
    }
    StripData {
        id: second
        model: Mixer.outputs
        channel: 2 * Math.max(0, root.pair) + 1
    }
    component Level: Column {
        id: level
        required property StripData strip
        property string text
        readonly property string path: strip.path + "/level"
        width: root.width
        spacing: 4

        PanelLevel {
            width: parent.width
            text: level.text
            path: level.path
            level: level.strip.level
            accent: root.accent
            field.objectName: "typed"
        }
        LevelSlider {
            id: slider
            property string held // what the drag began with
            objectName: "slider"
            width: parent.width
            accent: Theme.hue(root.pair)
            position: level.strip.position
            Accessible.name: qsTr("Level of %1").arg(level.text)
            onEditStarted: {
                held = level.path;
                Mixer.beginEdit(held);
            }
            onEdited: position => Mixer.set(held || level.path, Levels.fromPosition(position, maxLevel))
            onEditFinished: {
                Mixer.endEdit(held);
                held = "";
            }
        }
    }
    Level {
        objectName: "mainLevel"
        strip: first
        text: first.linked ? (first.name + second.name === "" ? "" : Mixer.pairName(2, first.channel)) : first.name
    }
    Level {
        objectName: "mainLevelRight"
        visible: !first.linked && second.valid
        strip: second
        text: second.name
    }
}
