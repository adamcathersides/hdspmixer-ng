// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The name of an input or playback, beside its row.
Rectangle {
    id: root

    required property int index // through both kinds
    required property int inputRows
    property bool hot: false
    readonly property bool linked: source.linked
    readonly property alias text: name.text
    readonly property alias truncated: name.truncated
    readonly property real wanted: name.implicitWidth + 2 * padding + linkSpace
    readonly property int padding: 8
    readonly property int linkSpace: 12 // for the sign between two rows

    readonly property StripModel strips: index < inputRows ? Mixer.inputs : Mixer.playbacks
    readonly property int stripIndex: index < inputRows ? index : index - inputRows

    color: Theme.plate ? (hot ? Theme.plate.hot : Theme.plate.ground) : hot ? Theme.raised : Theme.ground

    StripData {
        id: source
        model: root.strips
        channel: root.stripIndex
    }
    Label {
        id: name
        x: root.padding
        width: parent.width - 2 * root.padding - root.linkSpace
        height: parent.height
        horizontalAlignment: Text.AlignRight
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideMiddle
        text: source.name
        color: Theme.plate?.ink ?? (root.hot ? Theme.ink : Theme.dim)
    }
    GroupMark { strip: source }
    HoverHandler {
        onHoveredChanged: hovered && name.truncated ? Tips.show(root, root.text) : Tips.hide(root)
    }
}
