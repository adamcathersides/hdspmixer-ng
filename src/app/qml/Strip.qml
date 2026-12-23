// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// One channel, or both of a linked pair: then strip is the first, whose controls
// move the partner's along.
Item {
    id: root

    required property int row // see MixerClient
    required property StripData strip
    required property StripData partner
    property bool stereo: false
    property color accent: Theme.ink
    property bool selected: false // an output whose mix is shown
    property bool wheelAdjusts: true
    readonly property int nameSize: name.fittingSize
    property int partnerNameSize: Theme.fontSize
    property int badgeRoom: 0 // kept free at the bottom of an output
    readonly property bool talks: strip.role === "talk" || stereo && partner.role === "talk"
    readonly property bool output: row === 2
    readonly property string levelPath: strip.path + (output ? "" : "/send/" + (Mixer.selectedPair + 1)) + "/level"
    readonly property string panPath: strip.path + "/send/" + (Mixer.selectedPair + 1) + "/pan"
    readonly property bool muted: strip.muted || stereo && partner.muted
    readonly property bool soloed: strip.soloed || stereo && partner.soloed
    readonly property bool audible: strip.audible || stereo && partner.audible
    // What it is called, for people who cannot see it.
    readonly property string title: name.text
    signal pressed
    signal menuRequested(real x, real y)
    signal identityChanged // it shows another channel

    // From top to bottom, for the keyboard.
    readonly property list<Item> controls: [select, name, pan, fader, level, mute, solo]

    function editName() {
        name.edit();
    }
    // The control that has the focus within its row's list, which remembers one
    // even while the focus is elsewhere. Or null.
    function focusedControl(): T.Control {
        for (const control of controls)
            if (control.focus || (control as EditableText)?.holdsFocus)
                return control as T.Control;
        return null;
    }
    function cancelEdits() {
        name.cancel();
        level.cancel();
        endDrags();
    }
    // What is being typed stays.
    function endDrags() {
        fader.cancel();
        pan.cancel();
    }

    // Remembers what a drag began with: another mix may be selected meanwhile.
    component Hold: QtObject {
        property string path
        function begin(which: string) {
            path = which;
            Mixer.beginEdit(path);
        }
        function end() {
            Mixer.endEdit(path);
            path = "";
        }
    }
    Hold { id: levelHold }
    Hold { id: panHold }
    property string typedPath // where a level that is being typed belongs

    Connections {
        target: root.strip
        function onIdentityChanged() {
            root.cancelEdits();
            root.identityChanged();
        }
    }
    // What was typed for one channel is not for two, nor the other way round.
    onStereoChanged: {
        name.cancel();
        level.cancel();
    }

    // --- Where things are

    readonly property int side: 5
    readonly property int zoneTop: output ? 6 + 4 + 5 + 17 + 5 : 6 + 17 + 5 + 13 + 5
    readonly property int zoneBottom: height - 6 - (output ? badgeRoom : 21 + 5) - 17 - 5
    readonly property int meterWidth: stereo ? Math.max(10, Math.min(12, Math.round(width * 0.09))) : Math.max(8, Math.min(12, Math.round(width * 0.13)))
    readonly property int metersWidth: stereo ? 2 * meterWidth + 2 : meterWidth
    readonly property int faderWidth: Math.min(46, stereo ? width / 2 - 16 : width - 17 - meterWidth)
    // On a stereo strip, room below for the link button between level and L R.
    readonly property int faderGap: stereo ? 26 : Math.min(12, Math.max(5, Math.round(width / 12)))
    // The fader and its meters are centred as one.
    readonly property int faderX: Math.round((width - faderWidth - faderGap - metersWidth) / 2)
    readonly property int metersX: faderX + faderWidth + faderGap

    T.AbstractButton {
        id: select
        objectName: "select"
        x: root.side
        y: 6
        width: root.width - 2 * root.side
        height: 4
        visible: root.output
        focusPolicy: Qt.StrongFocus
        onClicked: root.pressed()
        Keys.onReturnPressed: root.pressed()
        Keys.onEnterPressed: root.pressed()
        Accessible.role: Accessible.RadioButton
        Accessible.name: qsTr("Show the mix to %1").arg(root.title)
        Accessible.checkable: true
        Accessible.checked: root.selected
        background: Rectangle {
            radius: 2
            color: root.accent
            opacity: root.selected ? 1 : 0.4
            Behavior on opacity { NumberAnimation { duration: Theme.transition } }
        }
        FocusRing {
            accent: root.accent
            anchors.margins: -3
            visible: select.visualFocus
        }
    }

    NameField {
        id: name
        objectName: "name"
        x: 2 // less than the others, for long names
        y: root.output ? 15 : 6
        width: root.width - 4
        accent: root.accent
        textSize: Math.min(root.nameSize, root.partnerNameSize)
        text: {
            if (!root.stereo)
                return root.strip.name;
            // pairName depends on both names, but does not say when they change.
            return root.strip.name + root.partner.name === "" ? "" : Mixer.pairName(root.row, root.strip.channel);
        }
        originalName: root.stereo ? root.strip.originalName + " / " + root.partner.originalName : root.strip.originalName
        onCommitted: typed => root.stereo ? Mixer.renamePair(root.row, root.strip.channel, typed)
                                          : Mixer.rename(root.row, root.strip.channel, typed)
    }

    PanControl {
        id: pan
        objectName: "pan"
        x: root.side
        y: 28
        width: root.width - 2 * root.side
        visible: !root.output
        accent: root.accent
        stereo: root.stereo
        value: root.strip.pan
        partnerValue: root.partner.pan
        wheelAdjusts: root.wheelAdjusts
        Accessible.name: (stereo ? qsTr("Stereo width of %1") : qsTr("Pan of %1")).arg(root.title)
        onEditStarted: panHold.begin(root.panPath)
        onEdited: value => Mixer.set(panHold.path || root.panPath, value)
        onEditFinished: panHold.end()
    }

    Item {
        id: zone
        y: root.zoneTop
        width: root.width
        height: root.zoneBottom - y
        opacity: root.audible ? 1 : 0.38
        Behavior on opacity { NumberAnimation { duration: Theme.transition } }

        Fader {
            id: fader
            objectName: "fader"
            x: root.faderX
            width: root.faderWidth
            height: parent.height
            accent: root.accent
            maxLevel: root.output ? 1 : 2
            position: root.strip.position
            defaultPosition: Levels.toPosition(1, maxLevel)
            wheelAdjusts: root.wheelAdjusts
            Accessible.name: qsTr("Level of %1").arg(root.title)
            onEditStarted: levelHold.begin(root.levelPath)
            onEdited: position => Mixer.set(levelHold.path || root.levelPath, Levels.fromPosition(position, maxLevel))
            onEditFinished: levelHold.end()
        }

        // The over light is above the fader's travel, the bar next to it.
        MeterItem {
            objectName: "meter"
            x: root.metersX
            y: 4
            width: root.meterWidth
            height: parent.height - 14
            source: Mixer.meters
            look: Look
            colors: Theme.meter
            index: root.strip.meterIndex
        }
        MeterItem {
            objectName: "partnerMeter"
            x: root.metersX + root.meterWidth + 2
            y: 4
            width: root.meterWidth
            height: parent.height - 14
            source: Mixer.meters
            look: Look
            colors: Theme.meter
            index: root.partner.meterIndex
            visible: root.stereo
        }
        MouseArea {
            x: root.metersX - 2
            width: root.metersWidth + 4
            height: parent.height
            hoverEnabled: true
            onEntered: Tips.show(this, qsTr("Click to clear the held peaks and over lights of all channels"))
            onExited: Tips.hide(this)
            onClicked: Mixer.meters.clearHeld()
        }
    }

    // Over the top end of the fader, which takes no travel from it. The cap passes under it.
    Loader {
        x: Math.round(root.faderX + (root.faderWidth - width) / 2)
        y: root.zoneTop + 3
        active: root.talks
        sourceComponent: RoleBadge {
            objectName: "talkBadge"
            text: qsTr("Talk")
            lit: Mixer.talkback
            litColor: Theme.talk
            litTextColor: Theme.talkInk
        }
    }

    LevelField {
        id: level
        objectName: "level"
        x: root.stereo ? root.faderX + (root.faderWidth - width) / 2 : (root.width - width) / 2
        y: root.zoneBottom + 5
        width: root.stereo ? Math.min(46, 2 * (Math.floor(root.width / 2) - 8 - root.faderX) - root.faderWidth) : Math.min(60, root.width - 22)
        accent: root.accent
        level: root.strip.level
        offInk: root.selected && Theme.levelGround.a === 0 ? Theme.selectedFaint : Theme.faint
        maxLevel: root.output ? 1 : 2
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Level of %1 in dB").arg(root.title)
        Accessible.description: text
        onEditingChanged: if (editing) root.typedPath = root.levelPath
        onEdited: level => Mixer.set(root.typedPath, level)
    }
    Label {
        x: root.metersX
        y: level.y
        width: root.meterWidth
        height: 17
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: root.selected ? Theme.selectedFaint : Theme.faint
        text: qsTr("L")
        visible: root.stereo
    }
    Label {
        x: root.metersX + root.meterWidth + 2
        y: level.y
        width: root.meterWidth
        height: 17
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: root.selected ? Theme.selectedFaint : Theme.faint
        text: qsTr("R")
        visible: root.stereo
    }

    ToggleButton {
        id: mute
        objectName: "mute"
        x: root.side
        y: root.height - 27
        width: Math.floor((root.width - 2 * root.side - 3) / 2)
        visible: !root.output
        text: qsTr("M")
        on: root.muted
        onColor: Theme.mute
        onTextColor: Theme.muteInk
        accent: root.accent
        Accessible.name: qsTr("Mute %1").arg(root.title)
        onActivated: Mixer.set(root.strip.path + "/mute", on ? 0 : 1)
    }
    ToggleButton {
        id: solo
        objectName: "solo"
        x: root.width - root.side - width
        y: mute.y
        width: mute.width
        visible: !root.output
        text: qsTr("S")
        on: root.soloed
        onColor: Theme.solo
        onTextColor: Theme.soloInk
        accent: root.accent
        Accessible.name: qsTr("Solo %1").arg(root.title)
        onActivated: Mixer.set(root.strip.path + "/solo", on ? 0 : 1)
    }

    GroupMark {
        strip: root.strip
        partner: root.stereo ? root.partner : null
    }

    // On top, to see every press first. It lets the left button through.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: event => {
            Tips.hideAny();
            root.pressed();
            if (event.button === Qt.RightButton)
                root.menuRequested(event.x, event.y);
            else
                event.accepted = false;
        }
    }
}
