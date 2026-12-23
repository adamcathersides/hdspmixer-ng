// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

Window {
    id: root

    readonly property bool ready: Mixer.connected && Mixer.cardPresent && Mixer.outputs.count > 0

    title: Mixer.cardName === "" ? "hdspmixer-ng" : Mixer.cardName
    color: Theme.ground
    width: 1600
    height: 960
    minimumWidth: 640
    minimumHeight: 400
    visible: false
    Component.onCompleted: {
        width = Math.min(width, Screen.desktopAvailableWidth);
        height = Math.min(height, Screen.desktopAvailableHeight);
        visible = true;
    }

    Binding {
        target: Mixer
        property: "metersWanted"
        value: root.visible && root.visibility !== Window.Minimized
    }

    Shortcut { sequence: "1"; onActivated: mixer.toggleRow(0) }
    Shortcut { sequence: "2"; onActivated: mixer.toggleRow(1) }
    Shortcut { sequence: "3"; onActivated: mixer.toggleRow(2) }
    Shortcut { sequence: "M"; onActivated: mixer.focusFirst() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: root.ready

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            spacing: 20

            Rectangle {
                Layout.rightMargin: -11
                implicitWidth: 12
                implicitHeight: 12
                radius: 6
                color: mixer.accent
            }
            Label {
                objectName: "title"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: 19
                font.weight: Font.DemiBold
                text: qsTr("Mix to %1").arg(Mixer.pairNames[Mixer.selectedPair] ?? "")
            }
            MasterSwitches {
                accent: mixer.accent
            }
            Label {
                readonly property string rate: ({
                    "single": qsTr("32\u201348 kHz"), "double": qsTr("64\u201396 kHz"), "quad": qsTr("128\u2013192 kHz")
                })[Mixer.sampleSpeed] ?? ""
                color: Theme.dim
                text: rate === "" ? Mixer.cardName : Mixer.cardName + ", " + rate
            }
        }

        MixerView {
            id: mixer
            objectName: "mixer"
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            enabled: root.ready
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: Theme.well

            Label {
                objectName: "hint"
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                color: Mixer.warnings.length > 0 ? Theme.solo : Theme.dim
                text: Mixer.warnings.length > 0 ? Mixer.warnings.join("   ") : [
                    qsTr("Click an output to edit its mix"),
                    qsTr("Double-click a fader for 0 dB, or a name to rename it"),
                    qsTr("Hold Shift for fine moves"),
                    qsTr("1, 2, 3 show or hide a row")
                ].join("      ")
            }
        }
    }

    MessageView {
        objectName: "message"
        anchors.fill: parent
        visible: !root.ready
        title: Mixer.connected ? qsTr("No sound card") : qsTr("Waiting for the mixer service")
        reason: !Mixer.connected ? qsTr("The card keeps playing as it was set. The mixer appears here as soon as hdspmixerd runs.")
              : Mixer.warnings.length > 0 ? Mixer.warnings.join("\n") : qsTr("Looking for a card.")
    }

    Tip {
        anchors.fill: parent
    }
}
