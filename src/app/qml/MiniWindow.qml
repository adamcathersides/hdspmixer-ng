// SPDX-License-Identifier: GPL-2.0-or-later
// A small window with only the control room, beside the main one or without it.
import QtQuick

Window {
    id: root

    required property var main // the Main
    required property MixerView mixerView

    // Scaled, it would change with the size of the main window.
    property real zoomAtStart: 1
    readonly property real zoom: Look.sizing === "scaled" ? zoomAtStart : main.zoom
    readonly property int fitHeight: Math.ceil((panel.fitHeight + statusBar.implicitHeight) * zoom)
    onFitHeightChanged: Qt.callLater(fit)
    onZoomChanged: Qt.callLater(fit)
    function fit() {
        width = Math.ceil((Theme.panelWidth + 20) * zoom);
        height = Math.max(minimumHeight, Math.min(fitHeight, Screen.desktopAvailableHeight));
    }
    // For what only the main window has
    function inMain(act: var) {
        main.wake();
        act();
    }

    transientParent: null // it stays when the main one is closed
    title: Mixer.cardName === "" ? qsTr("Control room") : qsTr("Control room: %1").arg(Mixer.cardName)
    color: Theme.ground
    minimumWidth: Math.ceil(Theme.panelWidth * zoom)
    minimumHeight: Math.ceil(200 * zoom)
    visible: false
    Component.onCompleted: {
        zoomAtStart = Math.max(1, main.zoom);
        fit();
        visible = true;
        panel.takeFocus();
        requestActivate();
    }

    Shortcut { sequence: "N"; autoRepeat: false; onActivated: root.main.setMini(false) }
    Shortcut { sequence: "M"; enabled: root.main.ready; autoRepeat: false; onActivated: root.inMain(() => root.main.showView("mixer")) }
    Shortcut { sequence: "X"; enabled: root.main.ready; autoRepeat: false; onActivated: root.inMain(() => root.main.showView("matrix")) }
    Shortcut { sequence: "V"; enabled: root.main.ready; autoRepeat: false; onActivated: root.inMain(() => root.main.showView("meters")) }
    Shortcut { sequence: "K"; enabled: root.main.ready; autoRepeat: false; onActivated: root.main.showPage("card") }
    Shortcut { sequence: "Ctrl+,"; enabled: root.main.ready; autoRepeat: false; onActivated: root.main.showPage("settings") }
    Shortcut { sequence: "F1"; autoRepeat: false; onActivated: root.main.showPage("help") }
    Shortcut { sequence: "Ctrl+Z"; enabled: root.main.ready; onActivated: root.main.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: root.main.ready; onActivated: root.main.redo() }

    Item {
        width: root.width / root.zoom
        height: root.height / root.zoom
        scale: root.zoom
        transformOrigin: Item.TopLeft

        ControlPanel {
            id: panel
            objectName: "miniPanel"
            width: parent.width
            height: parent.height - statusBar.height
            visible: root.main.ready
            enabled: root.main.ready
            mini: true
            accent: root.mixerView.accent
            mixer: root.mixerView
            onMiniWanted: on => root.main.setMini(on)
            onRecalling: root.main.endDrags()
        }
        MessageView {
            objectName: "miniMessage"
            width: parent.width
            height: parent.height - statusBar.height
            visible: !root.main.ready
            title: root.main.messageTexts[0]
            reason: root.main.messageTexts[1]
            action: Launcher.canStart ? root.main.messageTexts[2] : ""
            onActed: Launcher.start()
        }
        StatusBar {
            id: statusBar
            objectName: "miniStatusBar"
            width: parent.width
            height: implicitHeight
            y: parent.height - height
            ready: root.main.ready
            compact: true
            onCardRequested: root.main.showPage("card")
        }
        Tip {
            anchors.fill: parent
        }
    }
}
