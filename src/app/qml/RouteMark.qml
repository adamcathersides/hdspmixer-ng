// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// Tells that a strip whose send is off here plays to other outputs, and to which. A
// click shows the first of them, see MixerClient::showPair. Up and Down come to it, but
// not Tab, which has enough to go through.
T.Control {
    id: root

    required property int row
    required property int channel
    property list<int> routes // output pairs, see StripModel
    readonly property bool shown: routes.length > 0
    signal followed // the strip shows another output, and this is gone
    readonly property list<string> names: routes.map(pair => Mixer.pairNames[pair] ?? "")
    readonly property string full: routes.length > 1 ? qsTr("\u2192 %1 outputs").arg(routes.length) : qsTr("\u2192 %1").arg(names[0] ?? "")
    // Where that does not fit on two lines, only the arrow: the rest is in the tip
    readonly property string text: words.contentWidth > width - 4 || words.lineCount > 2 ? "\u2192" : full
    readonly property string tip: !shown ? "" : (Mixer.perStrip ? qsTr("Routed to %1. Click to show the send to %2.")
                                                         : qsTr("Routed to %1. Click to show the mix to %2.")).arg(names.join(", ")).arg(names[0])

    height: 2 * Theme.badgeHeight
    focusPolicy: Qt.NoFocus
    Keys.onPressed: event => {
        if (![Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key))
            return;
        event.accepted = true;
        if (!event.isAutoRepeat)
            follow();
    }
    // Stays a little after a click, unseen: the second one of a double-click must not
    // reach the fader below, which it would set to 0 dB.
    visible: shown || guarding.running

    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.ignored: !shown
    Accessible.onPressAction: root.follow()

    function follow() {
        if (!shown)
            return;
        guarding.restart();
        Mixer.showPair(row, channel, routes[0]);
        followed();
    }

    Label {
        id: words
        visible: false
        width: root.width - 4
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.badgeFontSize
        font.weight: Theme.strongWeight
        text: root.full
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(root.width, Math.ceil(label.contentWidth) + 6)
        height: Math.max(Theme.badgeHeight, Math.min(root.height, Math.ceil(label.contentHeight) + 5))
        radius: Theme.badgeRadius
        color: Theme.badge
        visible: root.shown

        Rectangle { // in the colour of the output that a click shows
            objectName: "routeHue"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 }
            height: 2
            radius: Theme.corner(1)
            color: Theme.hue(root.routes[0] ?? 0)
        }
        FocusRing {
            accent: Theme.hue(root.routes[0] ?? 0)
            visible: root.visualFocus
        }
        Label {
            id: label
            anchors.centerIn: parent
            width: root.width - 4
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            lineHeight: 0.9
            font.pixelSize: Theme.badgeFontSize
            font.weight: Theme.strongWeight
            color: Theme.badgeInk
            text: root.text
        }
    }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onEntered: Tips.show(this, root.tip)
        onExited: Tips.hide(this)
        onClicked: root.follow()
    }
    Timer {
        id: guarding
        interval: Application.styleHints.mouseDoubleClickInterval
    }
}
