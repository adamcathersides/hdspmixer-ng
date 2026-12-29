// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The name and the large meter of one channel, or of both of a linked pair. Nothing here
// changes a level.
Item {
    id: root

    required property int row // see MixerClient
    required property StripData strip
    required property StripData partner
    property bool stereo: false
    property color accent: Theme.ink
    readonly property bool output: row === 2
    readonly property bool audible: strip.audible || stereo && partner.audible
    readonly property bool muted: strip.muted || stereo && partner.muted
    readonly property bool soloed: strip.soloed || stereo && partner.soloed
    readonly property bool groupMuted: [1, 2, 3, 4].some(n => (strip.muteGroups | (stereo ? partner.muteGroups : 0)) & 1 << (n - 1) && Mixer.groupSwitches[3 + n])
    readonly property alias text: name.text

    property int nameHeight: 18 // or that of two lines
    readonly property int metersTop: 8 + nameHeight + 4 // of the meters
    readonly property int count: stereo ? 2 : 1
    readonly property int gap: 3
    readonly property int each: Math.floor((width - 8 - (count - 1) * gap) / count) // room for one meter
    readonly property int meterWidth: Math.max(4, Math.min(44, each))
    readonly property int inset: Math.round((width - count * meterWidth - (count - 1) * gap) / 2)
    readonly property bool peaks: each >= 34 // room for the highest peak as a number

    Rectangle {
        width: parent.width - 8
        x: 4
        y: 3
        height: 3
        radius: Theme.corner(2)
        color: root.accent
        visible: root.output
    }
    Label {
        id: name
        objectName: "name"
        x: 2
        y: 8
        width: root.width - 4
        height: root.nameHeight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        // A long one is smaller, or goes on in the second line.
        wrapMode: height > 18 ? Text.WordWrap : Text.NoWrap
        maximumLineCount: height > 18 ? 2 : 1
        lineHeight: 0.9
        fontSizeMode: Text.Fit
        minimumPixelSize: 9
        elide: Text.ElideRight
        font.weight: Theme.strongWeight
        // pairName depends on both names, but does not say when they change.
        text: !root.stereo ? root.strip.name : root.strip.name + root.partner.name === "" ? "" : Mixer.pairName(root.row, root.strip.channel)
        HoverHandler {
            onHoveredChanged: hovered && name.truncated ? Tips.show(name, name.text) : Tips.hide(name)
        }
    }

    component Channel: Item {
        id: channel
        required property StripData of
        y: root.metersTop
        width: root.meterWidth
        height: root.height - y - 22
        Loader {
            width: parent.width
            active: root.peaks
            sourceComponent: PeakBox {
                objectName: "peakBox"
                width: channel.width
                index: channel.of.meterIndex
            }
        }
        MeterItem {
            objectName: "meter"
            y: root.peaks ? 19 : 0
            width: parent.width
            height: parent.height - y
            overLight: !root.peaks
            source: Mixer.meters
            look: Look
            colors: Theme.meter
            zoom: Theme.zoom
            index: channel.of.meterIndex
        }
    }
    Item {
        id: meters
        width: parent.width
        height: parent.height
        opacity: root.audible ? 1 : 0.38 // as in the mixer
        Behavior on opacity { NumberAnimation { duration: Theme.transition } }
        Channel {
            objectName: "first"
            x: root.inset
            of: root.strip
        }
        Channel {
            objectName: "second"
            x: root.inset + root.meterWidth + root.gap
            of: root.partner
            visible: root.stereo
        }
        MouseArea {
            y: root.metersTop
            width: parent.width
            height: parent.height - y - 22
            hoverEnabled: true
            onEntered: Tips.show(this, qsTr("Click to reset peaks and overs on all channels"))
            onExited: Tips.hide(this)
            onClicked: Mixer.meters.clearHeld()
        }
    }

    // Only to be read
    component Mark: Rectangle {
        id: mark
        property string text
        property color ink
        property bool lit: true // or else only a frame
        property color hue
        width: Math.min(18, (root.width - 6) / 2)
        height: 15
        radius: Theme.corner(3)
        color: lit ? hue : "transparent"
        border.color: hue
        border.width: lit ? 0 : 2
        Label {
            anchors.centerIn: parent
            text: mark.text
            font.pixelSize: Theme.noteFontSize
            font.weight: Theme.strongWeight
            color: mark.lit ? mark.ink : Theme.ink
        }
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 18
        spacing: 2
        Mark {
            objectName: "muted"
            visible: root.muted || root.groupMuted
            lit: root.muted
            text: qsTr("M")
            hue: Mixer.muteMaster ? Theme.mute : Theme.muteIdle
            ink: Mixer.muteMaster ? Theme.muteInk : Theme.muteIdleInk
        }
        Mark {
            objectName: "soloed"
            visible: root.soloed
            text: qsTr("S")
            hue: Mixer.soloMaster ? Theme.solo : Theme.soloIdle
            ink: Mixer.soloMaster ? Theme.soloInk : Theme.soloIdleInk
        }
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
