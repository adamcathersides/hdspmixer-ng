// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The highest peak of a channel since the last click, and its over light.
Rectangle {
    id: root

    property alias index: level.index
    readonly property alias text: label.text
    readonly property alias over: level.over
    property color offInk: Theme.levelOff

    implicitHeight: 15
    color: Theme.levelGround
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Highest peak: %1").arg(text)

    PeakLevel {
        id: level
        source: Mixer.meters
    }
    Label {
        id: label
        anchors.fill: parent
        anchors.rightMargin: level.over ? 9 : 0
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: Theme.controlFontSize
        color: level.over || level.text !== "" ? Theme.levelInk : root.offInk
        text: level.over ? qsTr("Ovr") : level.text !== "" ? level.text : "-\u221e"
    }
    Rectangle {
        objectName: "overLight"
        x: parent.width - 9
        y: Math.floor((parent.height - height) / 2)
        width: 6
        height: 6
        color: Theme.meter.over
        visible: level.over
    }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onEntered: Tips.show(root, qsTr("Highest peak. Click to reset peaks and overs on all channels"))
        onExited: Tips.hide(root)
        onClicked: Mixer.meters.clearHeld()
    }
}
