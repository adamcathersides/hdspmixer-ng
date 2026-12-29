// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Large meters of all channels, to be read from a distance. It has the rows that are
// unfolded in the mixer, and leaves out the channels that are hidden there.
FocusScope {
    id: root

    required property MixerView mixer
    property real covered: 0 // of the width, at the right
    property bool canDraw: true
    readonly property list<MixerRow> rows: mixer.rows.filter(row => row.expanded)
    function rowOf(row: int): Item { return repeater.itemAt(rows.findIndex(shown => shown.row === row)); }

    // Whole pixels, so that every meter is sharp
    readonly property int pairs: Math.max(1, ...rows.map(row => row.shown.length))
    readonly property int gaps: (pairs - 1) * Theme.pairGap
    readonly property int room: width - covered - Theme.labelWidth - 8
    readonly property int pairWidth: Math.max(2 * 32, Math.min(2 * 80, Math.floor((room - gaps) / pairs)))
    readonly property bool tallNames: pairWidth < 2 * 58 // two lines for each name
    readonly property int contentWidth: pairs * pairWidth + gaps
    readonly property int inset: Theme.labelWidth + Math.max(0, Math.floor((room - contentWidth) / 2))
    readonly property int gap: 8
    readonly property int foot: scroll.maxX > 0 ? 14 : 6
    readonly property int rowHeight: rows.length === 0 ? 0 : Math.floor((height - foot - (rows.length - 1) * gap) / rows.length)

    property alias scrollX: scroll.x
    readonly property alias maxScrollX: scroll.maxX
    Scroller {
        id: scroll
        viewWidth: root.room
        contentWidth: root.contentWidth
    }
    MouseArea {
        anchors.fill: parent
        onPressed: root.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: event => scroll.wheel(event)
    }

    Repeater {
        id: repeater
        model: root.canDraw ? root.rows : []
        Item {
            id: line
            required property MixerRow modelData
            required property int index
            readonly property int row: modelData.row
            function channelOf(channel: int): MeterChannel {
                const pair = pairsOf.itemAt(modelData.placeOf(channel)) as Pair;
                return pair ? pair.channelOf(channel & 1) : null;
            }
            y: index * (root.rowHeight + root.gap)
            width: root.width
            height: root.rowHeight

            Label {
                x: Math.round(root.inset - Theme.labelWidth / 2 - width / 2)
                y: Math.round((parent.height - height) / 2)
                rotation: -90
                color: Theme.dim
                text: line.modelData.hiddenCount > 0 ? qsTr("%1, %2 hidden").arg(line.modelData.title).arg(line.modelData.hiddenCount) : line.modelData.title
            }
            Item {
                x: root.inset
                width: Math.min(root.room, root.contentWidth)
                height: parent.height
                clip: scroll.maxX > 0
                Repeater {
                    id: pairsOf
                    model: line.modelData.shown
                    Pair {
                        x: index * (root.pairWidth + Theme.pairGap) - Math.round(root.scrollX)
                        width: root.pairWidth
                        height: line.height
                        row: line.row
                        model: line.modelData.model
                    }
                }
            }
        }
    }

    component Pair: Rectangle {
        id: pair
        required property int modelData // its number
        required property int index // its place
        property int row
        property StripModel model
        readonly property bool joined: left.linked && right.valid
        readonly property int half: Math.floor(width / 2)
        function channelOf(side: int): MeterChannel { return side === 1 && !joined ? second : first; }

        radius: Theme.stripRadius
        color: row === 2 ? Theme.outputStrip : Theme.strip
        border.color: Theme.stripLine
        border.width: Theme.stripLine.a > 0 ? 1 : 0

        StripData {
            id: left
            model: pair.model
            channel: 2 * pair.modelData
        }
        StripData {
            id: right
            model: pair.model
            channel: 2 * pair.modelData + 1
        }
        Rectangle {
            x: pair.half
            width: 1
            height: parent.height
            color: pair.row === 2 ? Theme.outputSplit : Theme.split
            visible: !pair.joined
        }
        MeterChannel {
            id: first
            width: pair.joined ? pair.width : pair.half
            height: pair.height
            row: pair.row
            strip: left
            partner: right
            stereo: pair.joined
            accent: Theme.hue(pair.modelData)
            nameHeight: root.tallNames ? 30 : 18
        }
        MeterChannel {
            id: second
            x: pair.half + 1
            width: pair.width - x
            height: pair.height
            visible: !pair.joined && right.valid
            row: pair.row
            strip: right
            partner: left
            accent: Theme.hue(pair.modelData)
            nameHeight: root.tallNames ? 30 : 18
        }
    }

    ScrollHandle {
        x: root.inset
        y: root.height - height - 1
        width: scroll.seenWidth
        orientation: Qt.Horizontal
        size: scroll.seenWidth / Math.max(root.contentWidth, 1)
        position: root.scrollX / Math.max(root.contentWidth, 1)
        onPositionChanged: if (pressed) root.scrollX = position * root.contentWidth
    }
    Label {
        objectName: "allFolded"
        anchors.centerIn: parent
        visible: root.canDraw && root.rows.length === 0
        color: Theme.dim
        text: qsTr("All rows are hidden. Press 1, 2 or 3 to show one.")
    }
    MessageView {
        objectName: "cannotDrawMeters"
        anchors.fill: parent
        visible: !root.canDraw
        title: qsTr("Meters unavailable")
        reason: qsTr("An OpenGL or Vulkan graphics driver is required.")
    }
}
