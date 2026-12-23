// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

Window {
    id: root

    readonly property bool ready: Mixer.connected && Mixer.cardPresent && Mixer.outputs.count > 0
    property bool matrixShown: false
    property bool wasReady: false
    property alias canDraw: matrix.canDraw
    property WindowMemory memory: null // must not go before this does
    property int panelFoldsBelow: 1100 // starts with the panel folded if it is narrower

    // Whatever goes on in the other view ends, because that is hidden and disabled.
    function showMatrix(show: bool) {
        matrixShown = show;
        (show ? matrix : mixer).forceActiveFocus(Qt.OtherFocusReason);
    }

    // Before undo, redo and the recall of a snapshot: what is being dragged is an edit
    // of its own, and the hand that is still there must not change what comes after it.
    function endDrags() {
        mixer.endDrags();
        matrix.cells.endDrag();
    }

    title: Mixer.cardName === "" ? "hdspmixer-ng" : Mixer.cardName
    color: Theme.ground
    width: 1600
    height: 960
    minimumWidth: 640
    minimumHeight: 400
    visible: false
    Component.onCompleted: {
        // The screen may be another than last time.
        const last = memory?.size ?? Qt.size(-1, -1);
        width = Math.max(minimumWidth, Math.min(last.width > 0 ? last.width : width, Screen.width, Screen.desktopAvailableWidth));
        height = Math.max(minimumHeight, Math.min(last.height > 0 ? last.height : height, Screen.height, Screen.desktopAvailableHeight));
        if (memory) {
            for (const row of memory.hiddenRows)
                mixer.rows[row].expanded = false;
            matrixShown = memory.matrix;
        }
        panel.expanded = (memory?.panel ?? true) && (memory?.maximized ? Screen.width : width) >= panelFoldsBelow;
        remembering = true;
        if (memory?.maximized)
            showMaximized();
        else
            visible = true;
    }

    // --- For the next time

    property bool remembering: false // not before everything is as it was
    onReadyChanged: {
        if (!ready || wasReady)
            return;
        // Only now it is known which mixes there are.
        if (memory)
            Mixer.selectedPair = memory.mix;
        wasReady = true;
    }
    function rememberSize() {
        if (!memory || !remembering || !visible)
            return;
        if (visibility === Window.Windowed)
            memory.size = Qt.size(width, height);
        if (visibility === Window.Windowed || visibility === Window.Maximized)
            memory.maximized = visibility === Window.Maximized;
    }
    // The size changes just before it is known to be that of a maximized window.
    onWidthChanged: Qt.callLater(rememberSize)
    onHeightChanged: Qt.callLater(rememberSize)
    onVisibilityChanged: Qt.callLater(rememberSize)
    onMatrixShownChanged: if (memory && remembering) memory.matrix = matrixShown
    Connections {
        target: Mixer
        function onChosenPairChanged() {
            if (root.memory && root.wasReady)
                root.memory.mix = Mixer.chosenPair;
        }
    }
    readonly property list<int> hiddenRows: [0, 1, 2].filter(row => !mixer.rows[row].expanded)
    onHiddenRowsChanged: if (memory && remembering) memory.hiddenRows = hiddenRows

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

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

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
                    HistoryButtons {
                        accent: mixer.accent
                        usable: root.ready
                        onUndoRequested: {
                            root.endDrags();
                            Mixer.undo();
                        }
                        onRedoRequested: {
                            root.endDrags();
                            Mixer.redo();
                        }
                    }
                    ViewSwitch {
                        accent: mixer.accent
                        matrix: root.matrixShown
                        onChosen: matrix => root.showMatrix(matrix)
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
                        anchors.rightMargin: panel.width
                        focus: true
                        visible: !root.matrixShown
                        enabled: root.ready && visible
                    }
                    MatrixView {
                        id: matrix
                        objectName: "matrix"
                        anchors.fill: parent
                        anchors.rightMargin: panel.width
                        visible: root.matrixShown
                        enabled: root.ready && visible
                    }
                    ControlPanel {
                        id: panel
                        objectName: "panel"
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: implicitWidth
                        enabled: root.ready
                        accent: mixer.accent
                        onRecalling: root.endDrags()
                        // In a narrow window it is no choice for wide ones.
                        onExpandedChanged: if (root.memory && root.remembering && root.width >= root.panelFoldsBelow) root.memory.panel = expanded
                    }
                }
            }

            MessageView {
                objectName: "message"
                anchors.fill: parent
                visible: !root.ready
                readonly property string calm: qsTr("The card keeps playing as it was set.")
                readonly property list<string> texts: Mixer.connected
                        ? [qsTr("No sound card"), Mixer.warnings.length > 0 ? Mixer.warnings.join("\n") : qsTr("Looking for a card."), ""]
                    : Mixer.lastError !== "" ? [qsTr("The mixer service cannot be used"), Mixer.lastError, ""]
                    : Launcher.starting ? [qsTr("Starting the mixer service"), calm, ""]
                    : Launcher.problem !== "" ? [qsTr("The mixer service could not be started"), Launcher.problem, qsTr("Try again")]
                    : root.wasReady ? [qsTr("The mixer service has stopped"), calm, qsTr("Start it again")]
                    : [qsTr("Waiting for the mixer service"), calm + " " + qsTr("The mixer appears here as soon as hdspmixerd runs."), qsTr("Start it")]
                title: texts[0]
                reason: texts[1]
                action: Launcher.canStart ? texts[2] : ""
                onActed: Launcher.start()
            }
        }

        StatusBar {
            Layout.fillWidth: true
            ready: root.ready
            readout: root.matrixShown ? matrix.readout : ""
            notice: matrix.canDraw ? "" : qsTr("No meters and no matrix: they need a graphics driver with OpenGL or Vulkan.")
            hints: root.matrixShown ? [
                qsTr("Click a cell for 0 dB or off"),
                qsTr("Drag or scroll to set the level, or type it"),
                qsTr("Hold Shift for fine moves"),
                qsTr("X for the mixer")
            ] : [
                qsTr("Click an output to edit its mix"),
                qsTr("Double-click a fader for 0 dB, or a name to rename it"),
                qsTr("Hold Shift for fine moves"),
                qsTr("1, 2, 3 show or hide a row"),
                qsTr("X for the matrix")
            ]
        }
    }

    Tip {
        anchors.fill: parent
    }
}
