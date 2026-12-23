// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

Window {
    id: root

    readonly property bool ready: Mixer.connected && Mixer.cardPresent && Mixer.outputs.count > 0
    property bool matrixShown: false

    // Whatever goes on in the other view ends, because that is hidden and disabled.
    function showMatrix(show: bool) {
        matrixShown = show;
        (show ? matrix : mixer).forceActiveFocus(Qt.OtherFocusReason);
    }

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
        value: root.visible && root.visibility !== Window.Minimized && !root.matrixShown
    }

    // In the matrix, digits are levels.
    Shortcut { sequence: "1"; enabled: !root.matrixShown; onActivated: mixer.toggleRow(0) }
    Shortcut { sequence: "2"; enabled: !root.matrixShown; onActivated: mixer.toggleRow(1) }
    Shortcut { sequence: "3"; enabled: !root.matrixShown; onActivated: mixer.toggleRow(2) }
    Shortcut {
        sequence: "M"
        enabled: root.ready
        onActivated: {
            root.showMatrix(false);
            mixer.focusFirst();
        }
    }
    Shortcut {
        sequence: "X"
        enabled: root.ready
        autoRepeat: false
        onActivated: root.showMatrix(!root.matrixShown)
    }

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
                text: root.matrixShown ? qsTr("Every source, every output") : qsTr("Mix to %1").arg(Mixer.pairNames[Mixer.selectedPair] ?? "")
            }
            MasterSwitches {
                accent: mixer.accent
            }
            ViewSwitch {
                accent: mixer.accent
                matrix: root.matrixShown
                onChosen: matrix => root.showMatrix(matrix)
            }
            Label {
                readonly property string rate: ({
                    "single": qsTr("32\u201348 kHz"), "double": qsTr("64\u201396 kHz"), "quad": qsTr("128\u2013192 kHz")
                })[Mixer.sampleSpeed] ?? ""
                color: Theme.dim
                text: rate === "" ? Mixer.cardName : Mixer.cardName + ", " + rate
            }
        }

        // Both always have their size, so that each keeps its scroll position.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            MixerView {
                id: mixer
                objectName: "mixer"
                anchors.fill: parent
                focus: true
                visible: !root.matrixShown
                enabled: root.ready && visible
            }
            MatrixView {
                id: matrix
                objectName: "matrix"
                anchors.fill: parent
                visible: root.matrixShown
                enabled: root.ready && visible
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: Theme.well

            Label {
                objectName: "hint"
                readonly property list<string> mixerHints: [
                    qsTr("Click an output to edit its mix"),
                    qsTr("Double-click a fader for 0 dB, or a name to rename it"),
                    qsTr("Hold Shift for fine moves"),
                    qsTr("1, 2, 3 show or hide a row"),
                    qsTr("X for the matrix")
                ]
                readonly property list<string> matrixHints: [
                    qsTr("Click a cell for 0 dB or off"),
                    qsTr("Drag or scroll to set the level, or type it"),
                    qsTr("Hold Shift for fine moves"),
                    qsTr("X for the mixer")
                ]
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16 + (readout.visible ? readout.width + 24 : 0)
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                color: Mixer.warnings.length > 0 ? Theme.solo : Theme.dim
                text: Mixer.warnings.length > 0 ? Mixer.warnings.join("   ")
                    : (root.matrixShown ? matrixHints : mixerHints).join("      ")
            }
            Label {
                id: readout
                objectName: "readout"
                anchors.right: parent.right
                anchors.rightMargin: 16
                height: parent.height
                width: Math.min(implicitWidth, parent.width * 0.6)
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideMiddle
                font.weight: Font.DemiBold
                visible: root.matrixShown
                text: matrix.readout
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
