// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Every input and playback to every output. The names stay in view while the
// cells scroll.
FocusScope {
    id: root

    property alias cells: cells
    // Without a graphics driver Qt leaves the cells out. Nobody can use what is
    // not there to be seen.
    property bool canDraw: GraphicsInfo.api !== GraphicsInfo.Software
    property real covered: 0 // as in MixerView
    property alias scrollX: scroll.x
    property alias scrollY: scroll.y
    readonly property alias maxScrollX: scroll.maxX
    readonly property alias maxScrollY: scroll.maxY
    // The cell that the user is at, in words; empty if there is none.
    readonly property string readout: {
        if (cells.shownRow < 0)
            return "";
        const gain = cells.level(cells.shownRow, cells.shownColumn);
        const text = nameOf(source, output) + ", " + cells.describe(gain);
        return gain === 0 || source.audible ? text
             : text + ", " + (source.muted ? qsTr("muted") : qsTr("silent while others are soloed"));
    }

    function columnHeader(i: int): MatrixColumnHeader { return columnHeaders.itemAt(i) as MatrixColumnHeader; }
    function rowHeader(i: int): MatrixRowHeader { return rowHeaders.itemAt(i) as MatrixRowHeader; }

    component Source: StripData {
        property int row
        model: cells.stripRow(row) === 0 ? Mixer.inputs : Mixer.playbacks
        channel: cells.channel(row)
    }
    component Output: StripData { model: Mixer.outputs }
    // Many playbacks are called like an input.
    function nameOf(from: StripData, to: StripData): string {
        const name = from.model === Mixer.playbacks ? qsTr("Playback %1").arg(from.name) : from.name;
        return qsTr("%1 to %2").arg(name).arg(to.name);
    }
    Source { id: source; row: cells.shownRow }
    Output { id: output; channel: cells.shownColumn }
    Source { id: focusSource; row: cells.focusRow }
    Output { id: focusOutput; channel: cells.focusColumn }

    // --- Sizes, in whole pixels

    readonly property int titleWidth: 24 // "Inputs", "Playback"
    readonly property int headerWidth: titleWidth + longest(rowHeaders, namesMade, 76, 150)
    readonly property int headerHeight: longest(columnHeaders, namesMade, 72, 118)
    property int namesMade: 0
    // The room that all names of a kind need, within limits.
    function longest(headers: Repeater, made: int, least: int, most: int): int {
        let size = least;
        for (let i = 0; i < headers.count; ++i)
            size = Math.max(size, (headers.itemAt(i) as MatrixColumnHeader)?.wanted ?? (headers.itemAt(i) as MatrixRowHeader)?.wanted ?? 0);
        return Math.min(Math.ceil(size), most);
    }

    readonly property int barSpace: 14
    readonly property int columns: Math.max(1, cells.matrix.shownColumns)
    // What the cells do not get: a line after each, and the gaps between pairs
    readonly property int between: columns + Math.floor((columns - 1) / 2) * cells.matrix.pairGap
    readonly property int cellWidth: Math.max(38, Math.min(64, Math.floor((width - headerWidth - barSpace - between) / columns)))
    // Room on both sides of a small matrix in a large window
    readonly property int cellsX: headerWidth + Math.max(0, Math.floor((width - headerWidth - barSpace - cells.matrix.width) / 2))

    Scroller {
        id: scroll
        viewWidth: cells.width
        viewHeight: cells.height
        covered: root.covered - root.barSpace
        contentWidth: cells.matrix.width
        contentHeight: cells.matrix.height
    }

    onVisibleChanged: if (visible) scroll.hold()

    // Under everything: gets the wheel wherever it turns.
    MouseArea {
        id: ground
        anchors.fill: parent
        onPressed: cells.forceActiveFocus(Qt.MouseFocusReason)
        onWheel: event => cells.wheel(event, ground)
    }

    MatrixCells {
        id: cells
        x: root.cellsX
        y: root.headerHeight + 1
        width: root.width - x - root.barSpace
        height: Math.max(0, root.height - y - (root.narrow ? root.barSpace : 6))
        enabled: root.canDraw
        scroll: scroll
        focus: true
        matrix.cellSize: Qt.size(root.cellWidth, 25)
        focusName: root.nameOf(focusSource, focusOutput)
    }
    readonly property bool narrow: cells.matrix.width > cells.width

    // --- Names

    Item {
        x: cells.x
        width: cells.width
        height: root.headerHeight
        clip: root.narrow

        Repeater {
            id: columnHeaders
            model: Mixer.outputs.count
            onItemAdded: ++root.namesMade
            MatrixColumnHeader {
                z: linked && index % 2 === 0 ? 1 : 0 // for the sign, which is on both
                visible: !Mixer.outputs.hiddenPairs.includes(index >> 1)
                x: cells.matrix.x + (cells.matrix.cellSize.width > 0 && cells.matrix.shownColumns > 0 ? cells.matrix.columnX(index) : 0)
                // The two of a pair are joined
                width: cells.matrix.cellSize.width + (index % 2 ? 0 : 1)
                height: root.headerHeight
                hot: cells.shownColumn === index
                onPressed: cells.forceActiveFocus(Qt.MouseFocusReason)

                LinkRings {
                    visible: parent.linked && parent.index % 2 === 0
                    x: parent.width - width / 2
                    y: parent.height - 16
                    color: Theme.plate?.ink ?? parent.hue
                }
            }
        }
    }

    Item {
        id: sources
        y: cells.y
        x: root.cellsX - root.headerWidth
        width: root.headerWidth
        height: cells.height
        clip: true

        Repeater {
            id: rowHeaders
            model: cells.matrix.rows
            onItemAdded: ++root.namesMade
            MatrixRowHeader {
                z: linked && index % 2 === 0 ? 1 : 0
                x: root.titleWidth
                visible: !strips.hiddenPairs.includes(stripIndex >> 1)
                y: cells.matrix.y + (cells.matrix.cellSize.height > 0 && cells.matrix.rows > 0 ? cells.matrix.rowY(index) : 0)
                width: root.headerWidth - root.titleWidth
                height: cells.matrix.cellSize.height + (index % 2 ? 0 : 1)
                inputRows: cells.matrix.inputRows
                hot: cells.shownRow === index

                LinkRings {
                    visible: parent.linked && parent.index % 2 === 0
                    x: parent.width - 3 - width / 2 - height
                    y: parent.height - height / 2
                    rotation: 90
                    color: Theme.plate?.ink ?? Theme.ink
                }
            }
        }

        // What kind of source, in the middle of what can be seen of them
        component Title: Label {
            property int first
            property int last
            property StripModel strips
            property string kind
            readonly property int hiddenCount: strips.hiddenPairs.length * 2
            text: hiddenCount > 0 ? qsTr("%1, %2 hidden").arg(kind).arg(hiddenCount) : kind
            readonly property real from: Math.max(0, cells.matrix.y + (cells.matrix.rows > 0 ? cells.matrix.rowY(first) : 0))
            readonly property real to: Math.min(sources.height, cells.matrix.y + (cells.matrix.rows > 0 ? cells.matrix.rowY(cells.matrix.nearRow(last, -1)) + 25 : 0))
            visible: to - from > width + 8
            x: (root.titleWidth - width) / 2
            y: Math.round((from + to - height) / 2)
            rotation: -90
            color: Theme.dim
        }
        Title {
            kind: qsTr("Inputs")
            strips: Mixer.inputs
            last: cells.matrix.inputRows - 1
        }
        Title {
            kind: qsTr("Playback")
            strips: Mixer.playbacks
            first: cells.matrix.inputRows
            last: cells.matrix.rows - 1
        }
    }

    // The divider goes on through the names.
    Rectangle {
        readonly property real at: cells.matrix.rows > 0 ? cells.matrix.y + cells.matrix.rowY(cells.matrix.inputRows) - 8 : 0
        x: sources.x + 6
        y: cells.y + at
        width: cells.x + Math.min(cells.width, cells.matrix.width) - x
        height: 1
        color: Theme.line
        visible: at > 0 && at < cells.height
    }

    ScrollHandle {
        id: horizontal
        x: cells.x
        y: root.height - height - 1
        width: scroll.seenWidth
        orientation: Qt.Horizontal
        size: scroll.seenWidth / Math.max(scroll.contentWidth, 1)
        position: scroll.x / Math.max(scroll.contentWidth, 1)
        onPositionChanged: if (pressed) scroll.x = position * scroll.contentWidth
    }
    ScrollHandle {
        id: vertical
        x: root.width - width - 1
        y: cells.y
        height: cells.height
        orientation: Qt.Vertical
        size: scroll.viewHeight / Math.max(scroll.contentHeight, 1)
        position: scroll.y / Math.max(scroll.contentHeight, 1)
        onPositionChanged: if (pressed) scroll.y = position * scroll.contentHeight
    }

    MessageView {
        objectName: "cannotDraw"
        anchors.fill: parent
        visible: !root.canDraw
        title: qsTr("Matrix unavailable")
        reason: qsTr("An OpenGL or Vulkan graphics driver is required. All levels remain adjustable in the mixer.")

        MouseArea { // nor is anything under it to be clicked
            anchors.fill: parent
            hoverEnabled: true
            onWheel: {}
        }
    }
}
