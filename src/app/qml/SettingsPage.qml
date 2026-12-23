// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// What the user can choose about the window. It lies over the right side, so that
// one sees at once what a choice does.
FocusScope {
    id: root

    property bool open: false
    property bool usable: true // closes when it no longer is
    property color accent: Theme.ink
    property Item opener: null // the button
    property Item view: null // what has the focus when there is no page
    property bool byButton: false

    function toggle() {
        open ? close() : show();
    }
    function show() {
        byButton = opener !== null && opener.activeFocus;
        open = true;
        themes.current?.forceActiveFocus(Qt.ShortcutFocusReason);
    }
    function close() {
        if (!open)
            return;
        // Not if the focus is in the mixer already. Also while the page is hidden.
        if (focus)
            (byButton ? opener : view)?.forceActiveFocus(Qt.OtherFocusReason);
        open = false;
    }
    // How much of a view's width is under the page.
    function overlap(view: Item): real {
        // Named here, because mapToItem does not say when its result changes.
        if (!open || width + x + view.x + view.width <= 0)
            return 0;
        return Math.max(0, Math.min(view.width, view.width - mapToItem(view, 0, 0).x));
    }
    onUsableChanged: if (!usable) close()

    width: 320
    enabled: open
    visible: opacity > 0
    opacity: open ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.transition } }

    // --- Parts

    component Part: Column {
        property alias title: heading.text
        width: parent.width
        spacing: 12
        SectionTitle {
            id: heading
            section: parent as Item
            font.pixelSize: Theme.largeFontSize
            font.weight: Font.DemiBold
        }
    }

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

    component Action: ToggleButton {
        implicitHeight: 28
        strength: enabled ? 1 : 0.4
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.checkable: false
    }

    // --- The page

    Rectangle {
        anchors.fill: parent
        color: Theme.page
        Rectangle {
            width: 1
            height: parent.height
            color: Theme.line
        }
    }
    // Nothing gets through to what is below.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: {}
    }

    Label {
        x: 16
        height: 44
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 19
        font.weight: Font.DemiBold
        text: qsTr("Settings")
    }
    Action {
        objectName: "closeSettings"
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 8
        text: qsTr("Close")
        onActivated: root.close()
    }

    Flickable {
        id: flick

        // Brings what the keyboard is on into view.
        readonly property Item focusItem: root.activeFocus ? root.Window.activeFocusItem : null
        onFocusItemChanged: {
            shownPart = null;
            if (!focusItem || !parts.contains(parts.mapFromItem(focusItem, focusItem.width / 2, 1))) // some stick out at the left
                return;
            reveal(focusItem);
        }
        function reveal(item: Item) {
            const top = item.mapToItem(parts, 0, 0).y;
            contentY = Math.max(0, Math.min(Math.max(contentY, top + item.height + 12 - height), top - 28));
        }

        // As much of a part as there is room for, also while it still grows. Until the
        // user goes somewhere else.
        property Item shownPart: null
        function show(part: Item) {
            shownPart = part;
            contentY = Math.max(0, Math.min(Math.max(contentY, part.y + part.height + 20 - height), part.y - 8));
        }
        onMovementStarted: shownPart = null

        anchors.fill: parent
        anchors.topMargin: 44
        contentHeight: parts.height + (Theme.bevel ? 28 : 20)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: ScrollHandle {}

        Column {
            id: parts
            x: 16
            y: Theme.bevel ? 8 : 4
            width: flick.width - 32
            spacing: Theme.bevel ? 28 : 24

            Part {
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
                            width: Math.floor((parts.width - 2 * themes.columnSpacing) / 3)
                            theme: Theme.all[index]
                            on: Theme.now === theme
                            accent: root.accent
                            onActivated: Look.theme = theme.name
                        }
                    }
                }
            }

            Part {
                title: qsTr("Meters")

                Choice {
                    id: shows
                    title: qsTr("Show")
                    setting: "meterShows"
                    options: [
                        { value: "both", text: qsTr("RMS and peak"), tip: qsTr("A bar for the RMS level, a line for the peak") },
                        { value: "peak", text: qsTr("Peak"), tip: qsTr("A bar for the peak level, and a line that holds it") },
                        { value: "rms", text: qsTr("RMS") }
                    ]
                }
                Choice {
                    title: qsTr("Range")
                    setting: "meterRange"
                    options: [40, 60, 90].map(range => ({ value: range, text: qsTr("%1 dB").arg(range) }))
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
                        { value: 0, text: qsTr("Off") },
                        { value: 1.5, text: qsTr("1.5 s") },
                        { value: 5, text: qsTr("5 s") },
                        { value: -1, text: qsTr("Until clicked"), tip: qsTr("Click any meter to clear them all") }
                    ]
                }
                Choice {
                    title: qsTr("Hold the over light")
                    setting: "overHold"
                    options: [
                        { value: "3", text: qsTr("3 s") },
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
                    T.SpinBox {
                        id: over
                        objectName: "overSamples"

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
                    Action {
                        objectName: "clearHeld"
                        text: qsTr("Clear peaks and overs")
                        onActivated: Mixer.meters.clearHeld()
                    }
                    Action {
                        objectName: "defaults"
                        enabled: !Look.metersAreDefault
                        text: qsTr("Back to defaults")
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
                onGrown: item => Qt.callLater(flick.reveal, item)
            }
            LoginSetting {
                width: parent.width
                accent: root.accent
                open: root.open
            }
            OscSetting {
                id: oscPart
                onUnfolded: flick.show(oscPart)
                onHeightChanged: if (flick.shownPart === oscPart) flick.show(oscPart)
                width: parent.width
                accent: root.accent
                open: root.open
            }
        }
    }
}
