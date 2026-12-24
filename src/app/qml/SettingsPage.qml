// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// What the user can choose about the window.
SidePage {
    id: root

    title: qsTr("Settings")
    closeName: "closeSettings"
    first: themes.current

    // --- Parts

    // One of several values. Left and right go through them.
    component Choice: Column {
        id: choice

        property string title
        property string setting // of Look
        property list<var> options // value, text, perhaps tip
        readonly property Item current: buttons.count > 0 ? buttons.itemAt(options.findIndex(option => option.value === Look[setting])) : null

        function step(by: int) {
            const to = buttons.itemAt(options.findIndex(option => option.value === Look[setting]) + by) as ToggleButton;
            if (!to)
                return;
            to.forceActiveFocus(Qt.TabFocusReason);
            to.activated();
        }

        width: parent.width
        spacing: 4
        opacity: enabled ? 1 : 0.4

        Label {
            color: Theme.dim
            text: choice.title
        }
        Rectangle {
            width: parent.width
            height: Theme.bevel ? 28 : 32
            radius: 6
            color: Theme.bevel ? "transparent" : Theme.well

            RowLayout {
                anchors.fill: parent
                anchors.margins: Theme.bevel ? 0 : 3
                spacing: Theme.bevel ? 4 : 2
                Keys.onLeftPressed: choice.step(-1)
                Keys.onRightPressed: choice.step(1)

                Repeater {
                    id: buttons
                    model: choice.options
                    ToggleButton {
                        required property var modelData
                        objectName: choice.setting + "=" + modelData.value
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        accent: root.accent
                        plain: !Theme.bevel
                        on: Look[choice.setting] === modelData.value
                        focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
                        text: modelData.text
                        tip: modelData.tip ?? ""
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: choice.title + ": " + text
                        onActivated: Look[choice.setting] = modelData.value
                    }
                }
            }
        }
    }

    component Switch: MasterSwitch {
        property string setting // of Look
        objectName: setting
        x: -10 // its text is in line with the others
        width: parent.width + 20
        plain: true
        onColor: "transparent"
        opacity: enabled ? 1 : 0.4
        accent: root.accent
        count: 1
        holdingColor: root.accent
        on: Look[setting]
        Accessible.name: text
        onActivated: Look[setting] = !on
    }

    component Step: ButtonGround {
        id: step
        property string sign
        property bool active: false
        width: 28
        height: 28
        radius: 3
        outlined: false
        instant: true
        ground: active ? (Theme.bevel ? Theme.hovered : Theme.popup) : Theme.raised
        Label {
            anchors.centerIn: parent
            font.weight: Font.DemiBold
            color: step.enabled ? Theme.ink : Theme.faint
            text: step.sign
        }
    }

    // --- The page

    PagePart {
        title: qsTr("Theme")

        Grid {
            id: themes

            readonly property Item current: previews.count > 0 ? previews.itemAt(index) : null
            readonly property int index: Array.from(Theme.all).indexOf(Theme.now)
            function step(by: int) {
                const to = previews.itemAt(index + by) as ThemePreview;
                if (!to)
                    return;
                to.forceActiveFocus(Qt.TabFocusReason);
                to.activated();
            }

            columns: 3
            columnSpacing: 9
            rowSpacing: 10
            Keys.onLeftPressed: step(-1)
            Keys.onRightPressed: step(1)
            Keys.onUpPressed: step(-columns)
            Keys.onDownPressed: step(columns)

            Repeater {
                id: previews
                model: Theme.all.length
                ThemePreview {
                    required property int index
                    objectName: "theme=" + theme.name
                    width: Math.floor((root.partsWidth - 2 * themes.columnSpacing) / 3)
                    theme: Theme.all[index]
                    on: Theme.now === theme
                    accent: root.accent
                    onActivated: Look.theme = theme.name
                }
            }
        }
    }

    PagePart {
        title: qsTr("Faders")

        Switch {
            setting: "faderDoubleClick"
            text: qsTr("Double-click for 0 dB")
            tip: qsTr("The Home key does that as well, whether this is on or off")
        }
    }

    PagePart {
        title: qsTr("Meters")

        Choice {
            id: shows
            title: qsTr("Show")
            setting: "meterShows"
            options: [
                { value: "both", text: qsTr("RMS and peak"), tip: qsTr("A bar for the RMS level, a line for the peak") },
                { value: "peak", text: qsTr("Peak"), tip: qsTr("A bar for the peak level, and a line that holds it") },
                { value: "rms", text: qsTr("RMS"), tip: qsTr("Only a bar for the RMS level, which is closer to how loud it sounds") }
            ]
        }
        Choice {
            title: qsTr("Range")
            setting: "meterRange"
            options: [40, 60, 90].map(range => ({ value: range, text: qsTr("%1 dB").arg(range), tip: qsTr("The bottom of the meters is at \u2212%1 dB").arg(range) }))
        }
        Choice {
            title: qsTr("Fall")
            setting: "meterFall"
            options: [
                { value: "slow", text: qsTr("Slow"), tip: qsTr("8.3 dB per second") },
                { value: "medium", text: qsTr("Medium"), tip: qsTr("15 dB per second") },
                { value: "fast", text: qsTr("Fast"), tip: qsTr("23.7 dB per second") }
            ]
        }
        Choice {
            title: qsTr("Hold the peak line")
            setting: "meterHold"
            enabled: Look.meterShows !== "rms"
            options: [
                { value: 0, text: qsTr("Off"), tip: qsTr("The line falls at once") },
                { value: 1.5, text: qsTr("1.5 s"), tip: qsTr("The line stays for 1.5 seconds, then falls") },
                { value: 5, text: qsTr("5 s"), tip: qsTr("The line stays for 5 seconds, then falls") },
                { value: -1, text: qsTr("Until clicked"), tip: qsTr("Click any meter to clear them all") }
            ]
        }
        Choice {
            title: qsTr("Hold the over light")
            setting: "overHold"
            options: [
                { value: "3", text: qsTr("3 s"), tip: qsTr("The red light goes out after 3 seconds") },
                { value: "click", text: qsTr("Until clicked"), tip: qsTr("Click any meter to clear them all") }
            ]
        }
        Item {
            width: parent.width
            height: 28

            Label {
                id: overLabel
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.dim
                text: qsTr("Full-scale samples for an over")
            }
            HoverHandler {
                onHoveredChanged: hovered ? Tips.show(over, over.tip) : Tips.hide(over)
            }
            T.SpinBox {
                id: over
                objectName: "overSamples"
                readonly property string tip: qsTr("How many samples in a row have to be at full scale to light the over light. A higher number ignores shorter overs.")

                anchors.right: parent.right
                width: 92
                height: 28
                from: 1
                to: 15
                value: Look.overSamples
                focusPolicy: Qt.StrongFocus
                onValueModified: {
                    Look.overSamples = value;
                    value = Qt.binding(() => Look.overSamples); // moving it has ended that
                }
                Accessible.name: overLabel.text
                background: Rectangle {
                    radius: Theme.corner(3)
                    color: Theme.well
                    FocusRing {
                        accent: root.accent
                        visible: over.visualFocus
                    }
                }
                contentItem: Label {
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.weight: Font.DemiBold
                    color: Theme.square ? Theme.levelInk : Theme.ink
                    text: over.displayText
                }
                down.indicator: Step {
                    sign: "\u2212"
                    enabled: over.value > over.from
                    active: over.down.hovered || over.down.pressed
                }
                up.indicator: Step {
                    x: over.width - width
                    sign: "+"
                    enabled: over.value < over.to
                    active: over.up.hovered || over.up.pressed
                }
            }
        }
        Column {
            width: parent.width
            Switch {
                setting: "meterSegments"
                text: qsTr("Segments")
                tip: qsTr("Draws the meters as rows of small blocks")
            }
            Switch {
                setting: "meterRmsPlus3"
                enabled: Look.meterShows !== "peak"
                text: qsTr("RMS +3 dB")
                tip: qsTr("A sine at full scale then reads 0 dB")
            }
        }
        Row {
            spacing: 6
            PageAction {
                accent: root.accent
                objectName: "clearHeld"
                text: qsTr("Clear peaks and overs")
                tip: qsTr("Clears the held peak lines and over lights of all meters")
                onActivated: Mixer.meters.clearHeld()
            }
            PageAction {
                accent: root.accent
                objectName: "defaults"
                enabled: !Look.metersAreDefault
                text: qsTr("Back to defaults")
                tip: qsTr("Resets the meters only, not the theme or the rest")
                onActivated: {
                    const reason = focusReason;
                    Look.resetMeters(); // disables this button
                    shows.current.forceActiveFocus(reason);
                }
            }
        }
    }
    MidiSettings {
        width: parent.width
        accent: root.accent
        open: root.open
        onGrown: item => Qt.callLater(root.reveal, item)
    }
    LoginSetting {
        width: parent.width
        accent: root.accent
        open: root.open
    }
    OscSetting {
        id: oscPart
        onUnfolded: root.showPart(oscPart)
        onHeightChanged: if (root.shownPart === oscPart) root.showPart(oscPart)
        width: parent.width
        accent: root.accent
        open: root.open
    }
}
