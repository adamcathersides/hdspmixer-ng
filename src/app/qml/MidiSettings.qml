// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The part of the settings page about MIDI: which knob or button is for what, by device.
Column {
    id: root
    objectName: "midiSettings"

    property bool open: false // the page
    property color accent: Theme.ink
    property int unfolded: 0 // the mapping whose choices are shown
    readonly property string encoderTip: qsTr("Encoder increment and decrement values. Refer to the controller's documentation. An incorrect setting may cause no response, or movement in one direction only.")

    // Something else to go to when a mapping is removed
    function focusBeside(index: int, reason: int) {
        const other = rows.itemAt(index + 1) ?? rows.itemAt(index - 1);
        if (other)
            other.head.forceActiveFocus(reason);
        else
            nextItemInFocusChain(false)?.forceActiveFocus(reason);
    }
    signal grown(Item item) // it needs more room

    onOpenChanged: if (!open) unfolded = 0

    spacing: 12

    SectionTitle {
        section: root
        font.pixelSize: Theme.largeFontSize
        font.weight: Font.DemiBold
        text: qsTr("MIDI")
    }
    Label {
        objectName: "midiProblem"
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.error
        visible: text !== ""
        text: Mixer.midi.problem
    }
    Label {
        objectName: "midiHint"
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.dim
        text: qsTr("To assign a MIDI controller, right-click a mixer control and select Learn MIDI.")
    }

    // A device: its name, and whether it is told what the mixer does.
    component Device: Column {
        id: heading
        required property string name
        readonly property var about: Mixer.midi.devices.find(one => one.name === name) ?? ({ present: false, output: false, feedback: true })
        width: parent?.width ?? 0
        spacing: 2

        Label {
            objectName: "midiDevice"
            width: parent.width
            wrapMode: Text.Wrap
            font.weight: Font.DemiBold
            color: heading.about.present ? Theme.ink : Theme.dim
            text: heading.about.present ? heading.name : qsTr("%1 (not connected)").arg(heading.name)
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        MasterSwitch {
            objectName: "midiFeedback"
            x: -10 // its text is in line with the others
            width: parent.width + 20
            visible: heading.about.output || !heading.about.feedback
            plain: true
            onColor: "transparent"
            accent: root.accent
            count: 1
            holdingColor: root.accent
            on: heading.about.feedback
            text: qsTr("Send feedback")
            tip: qsTr("For controllers with indicators, LED rings or motorised faders")
            Accessible.name: qsTr("Send feedback to %1").arg(heading.name)
            onActivated: Mixer.setMidiFeedback(heading.name, !on)
        }
    }

    // There are none while nobody sees them.
    Repeater {
        id: rows
        model: root.open ? Mixer.midi : null
        Column {
            id: entry
            readonly property alias head: head
            required property int index
            required property int mappingId
            required property string device
            required property bool first
            required property bool present
            required property string source
            required property string target
            required property string path
            required property string shape
            required property string type
            required property string pickup
            required property string encoder
            required property string button
            readonly property bool turns: shape === "level" || shape === "pan"
            readonly property bool endless: turns && encoder !== "absolute"
            readonly property bool unfolded: root.unfolded === mappingId

            objectName: "mapping" + mappingId
            width: root.width
            spacing: 8
            onHeightChanged: if (unfolded) root.grown(entry)

            Loader {
                width: parent.width
                active: entry.first
                visible: active
                sourceComponent: Device { name: entry.device }
            }
            ToggleButton {
                id: head
                objectName: "mappingHead"
                width: parent.width
                implicitHeight: words.height + 12
                accent: root.accent
                Accessible.role: Accessible.Button
                Accessible.checkable: false
                Accessible.name: qsTr("%1 of %2: %3").arg(entry.source).arg(entry.device).arg(entry.target)
                Accessible.description: condition.text
                tip: entry.unfolded ? "" : qsTr("Click to edit or remove")
                onActivated: root.unfolded = entry.unfolded ? 0 : entry.mappingId
                contentItem: Item {
                    Column {
                        id: words
                        x: 10
                        y: 6
                        width: parent.width - 30
                        spacing: 1
                        Label {
                            objectName: "mappingTarget"
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: entry.target
                            color: entry.present && entry.path !== "" || head.hovered ? Theme.ink : Theme.dim
                        }
                        Label {
                            id: condition
                            objectName: "mappingState"
                            width: parent.width
                            wrapMode: Text.Wrap
                            font.pixelSize: Theme.noteFontSize
                            color: head.hovered ? Theme.ink : Theme.dim
                            text: entry.path !== "" ? entry.source : qsTr("%1. Unavailable at this sample rate.").arg(entry.source)
                        }
                    }
                    Label {
                        x: parent.width - width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        rotation: entry.unfolded ? 90 : 0
                        text: "\u203a"
                        font.pixelSize: Theme.arrowFontSize
                        color: head.hovered || head.visualFocus ? Theme.ink : Theme.dim
                    }
                }
            }
            Loader {
                x: 10
                width: parent.width - 20
                active: entry.unfolded
                visible: active
                sourceComponent: Column {
                    spacing: 10
                    ChoiceRow {
                        width: parent.width
                        visible: entry.turns && entry.type === "cc"
                        accent: root.accent
                        title: qsTr("Controller type")
                        name: "knob"
                        value: entry.endless
                        options: [
                            { value: false, text: qsTr("Absolute"), tip: qsTr("Transmits position. For faders and potentiometers.") },
                            { value: true, text: qsTr("Relative"), tip: qsTr("Transmits direction and amount of movement. For endless encoders.") }
                        ]
                        onChosen: value => { if (value !== entry.endless) Mixer.editMapping(entry.mappingId, "encoder", value ? "twosComplement" : "absolute"); }
                    }
                    ChoiceRow {
                        width: parent.width
                        visible: entry.endless
                        accent: root.accent
                        title: qsTr("Increment / decrement")
                        name: "encoder"
                        value: entry.encoder
                        options: [
                            { value: "twosComplement", text: "1 / 127", tip: root.encoderTip },
                            { value: "offset", text: "65 / 63", tip: root.encoderTip },
                            { value: "signBit", text: "1 / 65", tip: root.encoderTip },
                            { value: "signBitReversed", text: "65 / 1", tip: root.encoderTip }
                        ]
                        onChosen: value => Mixer.editMapping(entry.mappingId, "encoder", value)
                    }
                    ChoiceRow {
                        width: parent.width
                        visible: entry.turns && !entry.endless
                        accent: root.accent
                        title: qsTr("Takeover")
                        name: "pickup"
                        value: entry.pickup
                        options: [
                            { value: "soft", text: qsTr("Pickup"), tip: qsTr("No change until the controller matches the current value") },
                            { value: "jump", text: qsTr("Jump"), tip: qsTr("Immediately follows the controller. May cause a sudden level change.") }
                        ]
                        onChosen: value => Mixer.editMapping(entry.mappingId, "pickup", value)
                    }
                    ChoiceRow {
                        width: parent.width
                        visible: entry.shape === "switch"
                        accent: root.accent
                        title: qsTr("Button")
                        name: "button"
                        value: entry.button
                        options: [
                            { value: "toggle", text: qsTr("Toggle"), tip: qsTr("Latching: each press switches between on and off") },
                            { value: "follow", text: qsTr("Momentary"), tip: qsTr("On while the button is held") }
                        ]
                        onChosen: value => Mixer.editMapping(entry.mappingId, "button", value)
                    }
                    ToggleButton {
                        objectName: "removeMapping"
                        implicitHeight: 28
                        accent: root.accent
                        text: qsTr("Remove")
                        tip: qsTr("Remove this MIDI assignment")
                        Accessible.role: Accessible.Button
                        Accessible.checkable: false
                        Accessible.name: qsTr("Remove %1 for %2").arg(entry.source).arg(entry.target)
                        onActivated: {
                            root.focusBeside(entry.index, focusReason); // this button goes
                            Mixer.removeMapping(entry.mappingId);
                            root.unfolded = 0;
                        }
                    }
                }
            }
        }
    }
    Repeater {
        model: root.open ? Mixer.midi.idleDevices : null
        Device {
            required property string modelData
            name: modelData
        }
    }
}
