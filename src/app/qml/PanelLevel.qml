// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A level of the control panel: what it is called, and a field to type it in.
Item {
    id: root

    required property string path // see MixerClient::set
    property string text
    property alias level: field.level
    property alias field: field
    property color accent: Theme.ink

    implicitHeight: 23

    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        color: Theme.dim
    }
    Rectangle {
        anchors.fill: field
        radius: Theme.buttonRadius
        color: Theme.well
        visible: !Theme.square // else the field has it
    }
    LevelField {
        id: field
        anchors.right: unit.left
        anchors.rightMargin: 6
        width: 58
        height: root.height
        maxLevel: 1
        accent: root.accent
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("%1 in dB").arg(root.text)
        Accessible.description: text
        onEdited: level => Mixer.set(root.path, level)
    }
    LearnArea {
        parent: field
        path: root.path
    }
    Label {
        id: unit
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("dB")
        color: Theme.panelInk
    }
}
