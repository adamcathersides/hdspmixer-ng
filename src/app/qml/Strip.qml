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
    property bool peakBox: false
    property bool tabStop: true // Tab goes through its controls, see MixerRow.current
    readonly property bool talks: strip.role === "talk" || stereo && partner.role === "talk"
    readonly property bool output: row === 2
    readonly property string levelPath: strip.path + (output ? "" : "/send/" + (strip.pair + 1)) + "/level"
    readonly property string panPath: strip.path + "/send/" + (strip.pair + 1) + "/pan"
    // Has a button for the output pair that it shows
    readonly property bool choosesOutput: Mixer.perStrip && !output
    readonly property int outputRoom: choosesOutput ? Theme.outputRoom : 0
    readonly property bool muted: strip.muted || stereo && partner.muted
    // The numbers of the mute groups that mute it now
    readonly property list<int> mutedBy: {
        const groups = strip.muteGroups | (stereo ? partner.muteGroups : 0);
        return [1, 2, 3, 4].filter(n => groups & 1 << (n - 1) && Mixer.groupSwitches[3 + n]);
    }
    readonly property bool soloed: strip.soloed || stereo && partner.soloed
    readonly property bool audible: strip.audible || stereo && partner.audible
    // What it is called, for people who cannot see it.
    readonly property string title: name.text
    signal pressed
    signal menuRequested(real x, real y, string part) // see partAt; or "output"
    signal identityChanged // it shows another channel

    // From top to bottom, for the keyboard. Place names them.
    enum Place { Select, Name, Pan, Route, Fader, Level, Mute, Solo, Outputs }
    readonly property list<Item> controls: [select, name, pan, route, fader, level, mute, solo, outputs]

    // What a menu there is about: "level", "pan", "mute" or "solo"
    function partAt(x: real, y: real): string {
        return partOf([pan, mute, solo].find(item => item.visible && item.contains(mapToItem(item, x, y))) ?? null);
    }
    function partOf(control: Item): string {
        return control === pan ? "pan" : control === mute ? "mute" : control === solo ? "solo" : "level";
    }
    function pathOf(part: string, ofPartner = false): string {
        const path = ofPartner ? partner.path : strip.path;
        return part === "mute" || part === "solo" ? path + "/" + part
             : path + (output ? "" : "/send/" + (strip.pair + 1)) + "/" + part;
    }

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
    // On a plate, the name of an output is above the line in its colour.
    readonly property bool plate: Theme.plate !== null
    readonly property int peakTop: !output ? 6 + 17 + 5 + 13 + 4 : plate ? 5 + 17 + 3 + 4 : 6 + 4 + 5 + 17 + 4
    readonly property int zoneTop: peakTop + 1 + (peakBox ? 15 + 4 : 0)
    readonly property int zoneBottom: height - 6 - (output ? badgeRoom : 21 + 5) - outputRoom - 17 - 5
    readonly property int meterWidth: Theme.meterWidth > 0 ? Theme.meterWidth : grabBeside
    // As wide as it would be in any theme, so that a fader is always as easy to grab.
    readonly property int grabBeside: stereo ? Math.max(10, Math.min(12, Math.round(width * 0.09))) : Math.max(8, Math.min(12, Math.round(width * 0.13)))
    readonly property int metersWidth: stereo ? 2 * meterWidth + Theme.meterGap : meterWidth
    readonly property int faderWidth: Math.min(46, stereo ? width / 2 - 16 : width - 17 - grabBeside)
    // On a stereo strip, room below for the link button between level and L R.
    readonly property int faderGap: Theme.cap ? (stereo ? 17 : 0) : stereo ? 26 : Math.min(12, Math.max(5, Math.round(width / 12)))
    // The fader and its meters are centred as one. A small cap has room around it.
    readonly property int faderX: Math.max(0, Math.round((width - faderWidth - faderGap - metersWidth) / 2) - (Theme.cap ? 2 : 0))
    readonly property int meterInset: Theme.cap ? 0 : 4 // beside a small cap, a meter is as long as the fader
    readonly property int metersX: faderX + faderWidth + faderGap

    T.AbstractButton {
        id: select
        objectName: "select"
        x: root.plate ? 2 : root.side
        y: root.plate ? 22 : 6
        width: root.width - 2 * x
        height: root.plate ? 3 : 4
        visible: root.output
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        onClicked: root.pressed()
        Keys.onReturnPressed: root.pressed()
        Keys.onEnterPressed: root.pressed()
        Accessible.role: Accessible.RadioButton
        Accessible.name: qsTr("Show the mix to %1").arg(root.title)
        Accessible.checkable: true
        Accessible.checked: root.selected
        background: Rectangle {
            radius: Theme.corner(2)
            color: root.accent
            opacity: root.selected ? 1 : root.plate ? 0.8 : 0.4
            Behavior on opacity { NumberAnimation { duration: Theme.transition } }
        }
        FocusRing {
            accent: root.accent
            anchors.margins: -3
            visible: select.visualFocus
        }
    }

    // The mix that an input or playback is shown in
    Rectangle {
        x: 2
        y: 22
        width: root.width - 4
        height: 3
        color: root.accent
        visible: root.plate && !root.output
    }

    NameField {
        id: name
        objectName: "name"
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        x: 2 // less than the others, for long names
        y: root.plate ? 5 : root.output ? 15 : 6
        width: root.width - 4
        accent: root.accent
        plate: root.plate && root.selected ? root.accent : Theme.plate?.ground ?? "transparent"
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
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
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

    Loader {
        x: root.side
        y: root.peakTop
        width: root.width - 2 * root.side
        height: 15
        opacity: zone.opacity
        active: root.peakBox
        sourceComponent: Item {
            PeakBox {
                objectName: "peakBox"
                width: root.stereo ? Math.floor((parent.width - 4) / 2) : parent.width
                index: root.strip.meterIndex
                offInk: level.offInk
            }
            PeakBox {
                objectName: "partnerPeakBox"
                x: parent.width - width
                width: Math.floor((parent.width - 4) / 2)
                index: root.partner.meterIndex
                offInk: level.offInk
                visible: root.stereo
            }
        }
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
            focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
            x: root.faderX
            width: root.faderWidth
            height: parent.height
            accent: root.accent
            maxLevel: root.output ? 1 : 2
            position: root.strip.position
            defaultPosition: Levels.toPosition(1, maxLevel)
            wheelAdjusts: root.wheelAdjusts
            waitingAt: {
                const path = Mixer.midi.waitingPath;
                return path !== "" && (path === root.levelPath || root.stereo && path === root.pathOf("level", true)) ? Mixer.midi.waitingPosition : -1;
            }
            Accessible.name: qsTr("Level of %1").arg(root.title)
            onEditStarted: levelHold.begin(root.levelPath)
            onEdited: position => Mixer.set(levelHold.path || root.levelPath, Levels.fromPosition(position, maxLevel))
            onEditFinished: levelHold.end()
        }

        // The over light is above the fader's travel, the bar next to it.
        MeterItem {
            objectName: "meter"
            x: root.metersX
            y: root.meterInset
            width: root.meterWidth
            height: parent.height - (root.meterInset > 0 ? 14 : 0)
            overLight: !root.peakBox
            source: Mixer.meters
            look: Look
            colors: Theme.meter
            zoom: Theme.zoom
            index: root.strip.meterIndex
        }
        MeterItem {
            objectName: "partnerMeter"
            x: root.metersX + root.meterWidth + Theme.meterGap
            y: root.meterInset
            width: root.meterWidth
            height: parent.height - (root.meterInset > 0 ? 14 : 0)
            overLight: !root.peakBox
            source: Mixer.meters
            look: Look
            colors: Theme.meter
            zoom: Theme.zoom
            index: root.partner.meterIndex
            visible: root.stereo
        }
        MouseArea {
            x: root.metersX - 2
            width: root.metersWidth + 4
            height: parent.height
            hoverEnabled: true
            onEntered: Tips.show(this, qsTr("Click to reset peaks and overs on all channels"))
            onExited: Tips.hide(this)
            onClicked: Mixer.meters.clearHeld()
        }
    }

    // Over the top end of the fader, which takes no travel from it. The cap passes under it.
    Loader {
        x: Math.round(root.faderX + (root.faderWidth - width) / 2)
        y: root.zoneTop + (Theme.cap ? 0 : 3)
        active: root.talks
        sourceComponent: RoleBadge {
            objectName: "talkBadge"
            text: qsTr("Talk")
            lit: Mixer.talkback
            litColor: Theme.talk
            litTextColor: Theme.talkInk
        }
    }

    // In the same place, below that. The fader is at its lower end while this shows.
    RouteMark {
        id: route
        objectName: "routeMark"
        x: root.faderX
        y: root.zoneTop + (Theme.cap ? 0 : 3) + (root.talks ? Theme.badgeHeight + 2 : 0)
        width: root.faderWidth
        opacity: zone.opacity
        row: root.row
        channel: root.strip.channel
        routes: root.strip.routedTo
        onFollowed: if (activeFocus) fader.forceActiveFocus(Qt.TabFocusReason)
    }

    LevelField {
        id: level
        objectName: "level"
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        x: root.stereo ? root.faderX + (root.faderWidth - width) / 2 : (root.width - width) / 2
        y: root.zoneBottom + 5
        width: root.stereo ? Math.min(46, 2 * (Math.floor(root.width / 2) - 8 - root.faderX) - root.faderWidth) : Math.min(60, root.width - (Theme.square ? 19 : 22))
        accent: root.accent
        level: root.strip.level
        offInk: root.selected && Theme.levelGround.a === 0 ? Theme.selectedFaint : Theme.levelOff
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
        x: root.metersX + root.meterWidth + Theme.meterGap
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
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        x: root.side
        y: root.height - 27 - root.outputRoom
        width: Math.floor((root.width - 2 * root.side - 3) / 2)
        visible: !root.output
        text: qsTr("M")
        on: root.muted
        onColor: Mixer.muteMaster ? Theme.mute : Theme.muteIdle
        onTextColor: Mixer.muteMaster ? Theme.muteInk : Theme.muteIdleInk
        accent: root.accent
        tip: root.mutedBy.length === 0 ? "" : qsTr("Muted by mute group %1").arg(root.mutedBy.join(", "))
        Accessible.name: qsTr("Mute %1").arg(root.title)
        Accessible.description: tip
        onActivated: Mixer.set(root.strip.path + "/mute", on ? 0 : 1)

        Rectangle { // not lit by itself, but its group is
            objectName: "groupMuted"
            anchors.fill: parent
            radius: Theme.buttonRadius
            color: "transparent"
            border.color: mute.onColor
            border.width: 2
            visible: root.mutedBy.length > 0 && !mute.on
        }
    }
    ToggleButton {
        id: solo
        objectName: "solo"
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        x: root.width - root.side - width
        y: mute.y
        width: mute.width
        visible: !root.output
        text: qsTr("S")
        on: root.soloed
        onColor: Mixer.soloMaster ? Theme.solo : Theme.soloIdle
        onTextColor: Mixer.soloMaster ? Theme.soloInk : Theme.soloIdleInk
        accent: root.accent
        Accessible.name: qsTr("Solo %1").arg(root.title)
        onActivated: Mixer.set(root.strip.path + "/solo", on ? 0 : 1)
    }

    OutputButton {
        id: outputs
        objectName: "outputs"
        focusPolicy: root.tabStop ? Qt.StrongFocus : Qt.ClickFocus
        x: root.side
        y: root.height - height - 5
        width: root.width - 2 * root.side
        visible: root.choosesOutput
        pair: root.strip.pair
        title: root.title
        accent: root.accent
        onClicked: root.menuRequested(x, y + height + 2, "output")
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
                root.menuRequested(event.x, event.y, root.partAt(event.x, event.y));
            else
                event.accepted = false;
        }
    }
}
