// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The groups of faders, mutes and solos. A button of the faders or solos says whether
// they move together, one of the mutes mutes its group. The one the user is at shows its
// strips.
PanelSection {
    id: root

    property GroupButton pointed: null
    property GroupButton focused: null
    readonly property GroupButton shown: pointed ?? focused
    onShownChanged: {
        ShownGroup.kind = shown?.kind ?? "";
        ShownGroup.group = shown?.index ?? -1;
    }
    Component.onDestruction: ShownGroup.group = -1

    title: qsTr("Groups")

    component GroupButton: ToggleButton {
        id: button
        required property int index
        required property string kind
        required property string kindName
        required property int place // see MixerClient::groupsFilled
        readonly property bool mutes: kind === "mute"
        readonly property bool filled: Mixer.groupsFilled[place]
        readonly property bool hot: visible && hovered

        readonly property string path: "/group/" + kind + "/" + (index + 1)
        objectName: kind + "Group" + (index + 1)
        implicitWidth: Theme.bevel ? 29 : 33
        implicitHeight: 24
        strength: filled ? 1 : hovered || visualFocus ? 0.7 : 0.4
        accent: root.accent
        text: index + 1
        on: Mixer.groupSwitches[place]
        // An empty one of the others is on, too, but a light would say that it does something.
        readonly property bool dark: Theme.bevel !== null && !filled && !mutes
        readonly property bool idle: mutes && !Mixer.muteMaster
        onColor: dark ? (hovered ? Theme.hovered : Theme.raised) : idle ? Theme.muteIdle : mutes ? Theme.mute : Theme.groupOn
        onTextColor: dark ? Theme.dim : idle ? Theme.muteIdleInk : mutes ? Theme.muteInk : Theme.groupInk
        tip: !filled ? qsTr("Empty. Right-click a strip to put it in.")
                     : mutes ? (on ? qsTr("Unmute this group. Channels muted by their own M stay muted.") : qsTr("Mute this group"))
                             : on ? qsTr("Switch this group off") : qsTr("Switch this group on")
        Accessible.name: kindName + " " + (index + 1)
        Accessible.description: filled ? "" : qsTr("Empty")
        onActivated: Mixer.set(path, on ? 0 : 1)
        onHotChanged: root.pointed = hot ? button : root.pointed === button ? null : root.pointed
        onVisualFocusChanged: root.focused = visualFocus ? button : root.focused === button ? null : root.focused
        LearnArea { path: button.path }
    }

    Column {
        width: root.width
        spacing: 4

        Repeater {
            model: [{ kind: "fader", name: qsTr("Faders") }, { kind: "mute", name: qsTr("Mutes") }, { kind: "solo", name: qsTr("Solos") }]
            Item {
                id: line
                required property int index
                required property var modelData
                width: root.width
                height: buttons.height

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: line.modelData.name
                    color: Theme.dim
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 4
                    Repeater {
                        model: 4
                        GroupButton {
                            kind: line.modelData.kind
                            kindName: line.modelData.name
                            place: 4 * line.index + index
                        }
                    }
                }
            }
        }
    }
}
