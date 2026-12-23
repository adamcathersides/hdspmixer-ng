// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Two neighbouring channels, or one stereo strip if they are linked. It has the
// same size either way.
Item {
    id: root

    required property int index // of the pair
    required property int row
    required property StripModel model
    property color mixAccent: Theme.ink // for inputs and playbacks
    property bool wheelAdjusts: true
    readonly property bool output: row === 2
    readonly property color accent: output ? Theme.hue(index) : mixAccent
    readonly property bool selected: output && Mixer.selectedPair === index
    readonly property bool joined: left.linked && right.valid
    signal menuRequested(Strip strip, real x, real y)

    // The strip that shows a channel, 0 or 1 within the pair.
    function stripOf(side: int): Strip {
        return side === 1 && !joined && right.valid ? rightStrip : leftStrip;
    }
    function cancelEdits() {
        leftStrip.cancelEdits();
        rightStrip.cancelEdits();
    }

    StripData {
        id: left
        model: root.model
        channel: 2 * root.index
    }
    StripData {
        id: right
        model: root.model
        channel: 2 * root.index + 1
    }

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: !root.output ? Theme.strip
             : root.selected ? Qt.tint(Theme.strip, Qt.alpha(root.accent, 0.22)) : Theme.outputStrip
        Behavior on color { ColorAnimation { duration: Theme.transition } }
    }
    Rectangle {
        x: leftStrip.half
        width: 1
        height: parent.height
        color: root.output ? Theme.outputsGround : Theme.ground
        visible: !root.joined
    }

    Strip {
        id: leftStrip
        readonly property int half: Math.floor(root.width / 2)
        objectName: "left"
        width: root.joined ? root.width : half
        height: root.height
        row: root.row
        strip: left
        partner: right
        stereo: root.joined
        accent: root.accent
        selected: root.selected
        wheelAdjusts: root.wheelAdjusts
        onPressed: root.select()
        onMenuRequested: (x, y) => root.menuRequested(leftStrip, x, y)
    }
    Strip {
        id: rightStrip
        objectName: "right"
        x: leftStrip.half + 1
        width: root.width - x
        height: root.height
        visible: !root.joined && right.valid
        row: root.row
        strip: right
        partner: left
        accent: root.accent
        selected: root.selected
        wheelAdjusts: root.wheelAdjusts
        onPressed: root.select()
        onMenuRequested: (x, y) => root.menuRequested(rightStrip, x, y)
    }

    function select() {
        if (output)
            Mixer.selectedPair = index;
    }

    LinkButton {
        objectName: "link"
        x: leftStrip.half - Math.floor(width / 2)
        y: leftStrip.zoneBottom + 5
        linked: root.joined
        accent: root.accent
        visible: left.linkable
        Accessible.name: qsTr("Link %1 and %2").arg(left.name).arg(right.name)
        onClicked: Mixer.set(left.path + "/link", linked ? 0 : 1)
    }
}
