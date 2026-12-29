// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// What the user can choose about the window.
SidePage {
    id: root

    title: qsTr("Settings")
    closeName: "closeSettings"
    first: themes.current

    property bool fullscreen: false // the window
    signal fullscreenWanted(bool on)
    property bool trayFound: false

    // --- Parts

    component Choice: ChoiceRow {
        property string setting // of Look
        name: setting
        value: Look[setting]
        width: parent?.width ?? 0
        opacity: enabled ? 1 : 0.4
        accent: root.accent
        onChosen: value => Look[setting] = value
    }

    component Switch: SettingSwitch {
        property string setting // of Look
        objectName: setting
        opacity: enabled ? 1 : 0.4
        accent: root.accent
        on: Look[setting]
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
        title: qsTr("View")

        Choice {
            title: qsTr("Size")
            setting: "sizing"
            options: [
                { value: "traditional", text: qsTr("Traditional"), tip: qsTr("Fixed size (Ctrl+0)") },
                { value: "scaled", text: qsTr("Scaled"), tip: qsTr("All channels fit into the window (Z)") },
                { value: "zoom", text: qsTr("Zoom %1 %").arg(Look.zoom), tip: qsTr("Ctrl++ and Ctrl+\u2212 change it") }
            ]
        }
        SettingSwitch {
            objectName: "fullscreen"
            accent: root.accent
            on: root.fullscreen
            text: qsTr("Fullscreen")
            tip: qsTr("No window border (F11)")
            onActivated: root.fullscreenWanted(!on)
        }
        Column {
            width: parent.width
            Switch {
                setting: "trayIcon"
                enabled: root.trayFound
                on: Look.trayIcon && enabled
                text: qsTr("System tray icon")
                tip: qsTr("Closing the window then hides it. Quit from the icon's menu")
            }
            Label {
                objectName: "trayProblem"
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.dim
                visible: !root.trayFound
                text: qsTr("This desktop has no system tray.")
            }
        }
    }

    PagePart {
        title: qsTr("Faders")

        Switch {
            setting: "faderDoubleClick"
            text: qsTr("Double-click to set 0 dB")
            tip: qsTr("The Home key sets 0 dB regardless of this setting")
        }
        Switch {
            setting: "perStripOutputs"
            text: qsTr("Per-strip outputs")
            tip: qsTr("Each input and playback has its own output selector, instead of all showing the selected output (S)")
        }
    }

    PagePart {
        title: qsTr("Control room")

        Switch {
            setting: "viewButtons"
            text: qsTr("View buttons")
            tip: qsTr("Buttons for the mixer rows and Submix, as in the original hdspmixer")
        }
    }

    PagePart {
        title: qsTr("Meters")

        Choice {
            id: shows
            title: qsTr("Show")
            setting: "meterShows"
            options: [
                { value: "both", text: qsTr("RMS and peak"), tip: qsTr("Bar: RMS. Line: peak") },
                { value: "peak", text: qsTr("Peak"), tip: qsTr("Bar: peak. Line: peak hold") },
                { value: "rms", text: qsTr("RMS"), tip: qsTr("Bar: RMS") }
            ]
        }
        Choice {
            title: qsTr("Range")
            setting: "meterRange"
            options: [40, 60, 90].map(range => ({ value: range, text: qsTr("%1 dB").arg(range), tip: qsTr("Scale from \u2212%1 dB").arg(range) }))
        }
        Choice {
            title: qsTr("Release")
            setting: "meterFall"
            options: [
                { value: "slow", text: qsTr("Slow"), tip: qsTr("8.3 dB per second") },
                { value: "medium", text: qsTr("Medium"), tip: qsTr("15 dB per second") },
                { value: "fast", text: qsTr("Fast"), tip: qsTr("23.7 dB per second") }
            ]
        }
        Choice {
            title: qsTr("Peak hold")
            setting: "meterHold"
            enabled: Look.meterShows !== "rms"
            options: [
                { value: 0, text: qsTr("Off"), tip: qsTr("No peak hold") },
                { value: 1.5, text: qsTr("1.5 s"), tip: qsTr("1.5-second peak hold") },
                { value: 5, text: qsTr("5 s"), tip: qsTr("5-second peak hold") },
                { value: -1, text: qsTr("Until clicked"), tip: qsTr("Infinite hold. Click any meter to reset all") }
            ]
        }
        Choice {
            title: qsTr("Over hold")
            setting: "overHold"
            options: [
                { value: "3", text: qsTr("3 s"), tip: qsTr("3-second hold") },
                { value: "click", text: qsTr("Until clicked"), tip: qsTr("Infinite hold. Click any meter to reset all") }
            ]
        }
        Item {
            width: parent.width
            height: 28

            Label {
                id: overLabel
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.dim
                text: qsTr("Over threshold (samples)")
            }
            HoverHandler {
                onHoveredChanged: hovered ? Tips.show(over, over.tip) : Tips.hide(over)
            }
            T.SpinBox {
                id: over
                objectName: "overSamples"
                readonly property string tip: qsTr("Consecutive full-scale samples required to register an over")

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
                setting: "peakReadout"
                text: qsTr("Peak readout")
                tip: qsTr("The highest peak in dB above each fader, where there is room")
            }
            Switch {
                setting: "meterSegments"
                text: qsTr("Segments")
                tip: qsTr("Segmented meter display")
            }
            Switch {
                setting: "meterRmsPlus3"
                enabled: Look.meterShows !== "peak"
                text: qsTr("RMS +3 dB")
                tip: qsTr("AES-17: a full-scale sine reads 0 dB")
            }
        }
        Row {
            spacing: 6
            PageAction {
                accent: root.accent
                objectName: "clearHeld"
                text: qsTr("Reset peaks and overs")
                tip: qsTr("Reset held peaks and overs on all meters")
                onActivated: Mixer.meters.clearHeld()
            }
            PageAction {
                accent: root.accent
                objectName: "defaults"
                enabled: !Look.metersAreDefault
                text: qsTr("Restore defaults")
                tip: qsTr("Restores the meter settings only")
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
    WebSetting {
        id: webPart
        onUnfolded: root.showPart(webPart)
        onHeightChanged: if (root.shownPart === webPart) root.showPart(webPart)
        width: parent.width
        accent: root.accent
        open: root.open
    }
}
