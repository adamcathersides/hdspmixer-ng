// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Two neighbouring channels, or one stereo strip if they are linked. It has the
// same size either way.
Item {
    id: root

    required property int modelData
    readonly property int number: modelData // of the pair, in its row
    readonly property bool hidden: model.hiddenPairs.includes(number) // and shown for the moment
    required property int row
    required property StripModel model
    property color mixAccent: Theme.ink // for inputs and playbacks
    property bool wheelAdjusts: true
    property int badgeRoom: 0 // see Strip
    property bool peakBoxes: false
    property int current: 0 // see MixerRow
    readonly property bool holdsCurrent: current >> 1 === number
    // Whether its frame has room outside
    readonly property bool framed: selected && Theme.selectedOutset > 0
    readonly property string role: output ? left.role : ""
    readonly property bool output: row === 2
    readonly property color accent: output ? Theme.hue(number) : mixAccent
    readonly property bool selected: output && Mixer.selectedPair === number
    readonly property bool joined: left.linked && right.valid
    function accentOf(strip: StripData): color {
        return Mixer.perStrip && !output ? Theme.hue(strip.pair) : accent;
    }
    opacity: hidden ? 0.45 : 1
    signal menuRequested(Strip strip, real x, real y, string part)
    // Whatever refers to these strips must let go of them: they will show other
    // channels.
    signal letGo

    // The strip that shows a channel, 0 or 1 within the pair.
    function stripOf(side: int): Strip {
        return side === 1 && !joined && right.valid ? rightStrip : leftStrip;
    }
    function cancelEdits() {
        leftStrip.cancelEdits();
        rightStrip.cancelEdits();
    }
    function endDrags() {
        leftStrip.endDrags();
        rightStrip.endDrags();
    }
    // See Strip.focusedControl
    function focusedControl(): T.Control {
        return link.focus ? link : leftStrip.focusedControl() ?? rightStrip.focusedControl();
    }
    function release() {
        cancelEdits();
        letGo();
    }
    ListView.onPooled: release()

    // When the second strip goes, its focus goes to the first, and before that:
    // a hidden control no longer knows how it got the focus.
    property bool secondShown: true
    onJoinedChanged: {
        moveFocus();
        secondShown = !joined;
    }
    function moveFocus() {
        const control = joined ? rightStrip.focusedControl() : null;
        if (!control)
            return;
        const reason = control.focusReason; // read before it loses the focus
        const successor = leftStrip.controls[rightStrip.controls.indexOf(control)] as T.Control;
        rightStrip.cancelEdits();
        successor.focus = true;
        successor.focusReason = reason;
    }

    StripData {
        id: left
        model: root.model
        channel: 2 * root.number
    }
    StripData {
        id: right
        model: root.model
        channel: 2 * root.number + 1
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.stripRadius
        border.color: marked ? root.accent : Theme.stripLine
        border.width: marked ? Theme.selectedLine : Theme.stripLine.a > 0 ? 1 : 0
        readonly property bool marked: root.selected && Theme.selectedLine > 0 && !root.framed
        color: !root.output ? Theme.strip
             : root.selected ? Qt.tint(Theme.strip, Qt.alpha(root.accent, Theme.selectedTint)) : Theme.outputStrip
        Behavior on color { ColorAnimation { duration: Theme.transition } }
    }
    Rectangle {
        x: leftStrip.half
        y: Theme.stripLine.a > 0 ? 1 : 0
        width: 1
        height: parent.height - 2 * y
        color: root.output ? Theme.outputSplit : Theme.split
        visible: !root.joined
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -Theme.selectedOutset
        color: "transparent"
        border.color: root.accent
        border.width: Theme.selectedLine
        visible: root.framed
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
        badgeRoom: root.badgeRoom
        peakBox: root.peakBoxes
        tabStop: root.holdsCurrent && (root.joined || root.current % 2 === 0)
        partnerNameSize: root.joined ? Theme.controlFontSize : rightStrip.nameSize
        accent: root.accentOf(left)
        selected: root.selected
        wheelAdjusts: root.wheelAdjusts
        onPressed: root.select()
        onIdentityChanged: root.letGo()
        onMenuRequested: (x, y, part) => root.menuRequested(leftStrip, x, y, part)
    }
    Strip {
        id: rightStrip
        objectName: "right"
        x: leftStrip.half + 1
        width: root.width - x
        height: root.height
        visible: root.secondShown && right.valid
        row: root.row
        strip: right
        partner: left
        badgeRoom: root.badgeRoom
        peakBox: root.peakBoxes
        tabStop: root.holdsCurrent && root.current % 2 === 1
        partnerNameSize: leftStrip.nameSize
        accent: root.accentOf(right)
        selected: root.selected
        wheelAdjusts: root.wheelAdjusts
        onPressed: root.select()
        onIdentityChanged: root.letGo()
        onMenuRequested: (x, y, part) => root.menuRequested(rightStrip, x, y, part)
    }

    // A role is the pair's.
    Loader {
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height - height - 6
        active: root.role !== ""
        sourceComponent: Row {
            objectName: "badges"
            spacing: 2
            RoleBadge {
                objectName: "roleBadge"
                text: ({ "main": qsTr("Main"), "speakerB": qsTr("B") })[root.role] ?? qsTr("Ph %1").arg(root.role.slice(-1))
            }
            Loader {
                active: root.role === "main"
                visible: active
                sourceComponent: MonitorLights { objectName: "lights" }
            }
        }
    }

    function select() {
        if (output)
            Mixer.selectedPair = number;
    }

    LinkButton {
        id: link
        objectName: "link"
        focusPolicy: root.holdsCurrent ? Qt.StrongFocus : Qt.ClickFocus
        x: leftStrip.half - Math.floor(width / 2)
        y: leftStrip.zoneBottom + 5
        linked: root.joined
        accent: root.accentOf(left)
        visible: left.linkable
        Accessible.name: qsTr("Link %1 and %2").arg(left.name).arg(right.name)
        onClicked: Mixer.set(left.path + "/link", linked ? 0 : 1)
        LearnArea {
            path: left.path + "/link"
            what: qsTr("Learn MIDI for the link")
        }
    }
}
