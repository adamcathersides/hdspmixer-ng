// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

Window {
    id: root

    readonly property bool ready: Mixer.connected && Mixer.cardPresent && Mixer.outputs.count > 0
    property bool matrixShown: false
    property bool metersShown: false // never both
    readonly property Item view: metersShown ? meters : matrixShown ? matrix : mixer

    property bool wasReady: false
    readonly property bool tight: stage.width < 800 // too narrow for all of the header
    property alias canDraw: matrix.canDraw
    property WindowMemory memory: null // must not go before this does
    property int panelFoldsBelow: 1100 // starts with the panel folded if it is narrower

    // --- Size

    readonly property int leastWidth: 640
    readonly property int leastHeight: 400
    readonly property real zoom: mini ? miniZoom : Look.sizing === "scaled" ? fittingZoom : Look.sizing === "zoom" ? Math.min(Look.zoom / 100, width / leastWidth, height / leastHeight) : 1
    // All channels and rows fit into the window.
    readonly property real fittingZoom: {
        if (!ready || mini)
            return 1;
        const fits = Math.min(width / (mixer.fitWidth + panel.width), height / (header.height + mixer.fitHeight + statusBar.roomiest));
        return Math.max(0.5, Math.min(3, Math.floor(fits * 1000) / 1000));
    }
    Binding { target: Theme; property: "zoom"; value: root.zoom }
    // What is dragged would jump.
    onZoomChanged: endDrags()
    // To the next ten percent, from where it is
    function zoomBy(step: int) {
        const tens = Math.round(zoom * 1000) / 100;
        const next = step > 0 ? Math.floor(tens) + 1 : Math.ceil(tens) - 1;
        Look.zoom = Math.max(5, Math.min(30, next)) * 10;
        Look.sizing = "zoom";
    }

    // --- Fullscreen

    readonly property bool fullscreen: visibility === Window.FullScreen
    property bool maximizedBefore: false
    function setFullscreen(on: bool) {
        if (on === fullscreen)
            return;
        if (on) {
            maximizedBefore = visibility === Window.Maximized;
            showFullScreen();
        } else if (maximizedBefore) {
            showMaximized();
        } else {
            showNormal();
        }
    }

    // --- Mini window: only the control room

    property bool mini: false
    property real miniZoom: 1
    property size windowedSize // what it goes back to
    property bool sizeLost: false // the desktop only knows that of the mini window
    property bool maximizedBeforeMini: false
    property bool panelBeforeMini: true
    readonly property int miniHeight: Math.ceil((panel.fitHeight + statusBar.implicitHeight) * miniZoom)
    onMiniHeightChanged: if (mini) Qt.callLater(fitMini) // it depends on the window's height for a moment
    function fitMini() {
        if (!mini || visibility !== Window.Windowed)
            return;
        width = Math.ceil((Theme.panelWidth + 20) * miniZoom);
        height = Math.max(minimumHeight, Math.min(miniHeight, Screen.desktopAvailableHeight));
    }
    function setMini(on: bool) {
        if (on === mini || on && !ready)
            return;
        endDrags();
        if (on) {
            for (const page of [settings, card, help])
                page.close();
            maximizedBeforeMini = fullscreen ? maximizedBefore : visibility === Window.Maximized;
            panelBeforeMini = panel.expanded;
            miniZoom = Look.sizing === "scaled" ? Math.max(1, zoom) : zoom;
            if (memory && remembering)
                memory.fullscreen = false;
            mini = true;
            panel.expanded = true;
            if (visibility !== Window.Windowed)
                showNormal();
            fitMini();
            panel.takeFocus();
        } else {
            panel.expanded = panelBeforeMini;
            // The size first, or everything would be tiny for a moment.
            width = windowedSize.width;
            height = windowedSize.height;
            mini = false;
            sizeLost = maximizedBeforeMini;
            if (maximizedBeforeMini)
                showMaximized();
            view.forceActiveFocus(Qt.OtherFocusReason);
        }
    }
    // No longer maximized, it would be as small as the mini window was.
    Timer {
        interval: 100 // until it has the size from the desktop
        running: root.sizeLost && !root.mini && root.visible && root.visibility === Window.Windowed
        onTriggered: {
            root.width = root.windowedSize.width;
            root.height = root.windowedSize.height;
            root.sizeLost = false;
            Qt.callLater(root.rememberSize);
        }
    }
    // For what has no room in the mini window
    function inFull(act: var) {
        setMini(false);
        act();
    }
    Connections {
        target: Mixer.midi
        function onLearnChanged() {
            if (Mixer.midi.learnState !== "")
                root.setMini(false); // its line has no room either
        }
    }

    // --- System tray

    property Background background: null // likewise
    property QtObject tray: null // a Tray
    readonly property bool trayFound: tray?.available ?? false
    readonly property bool inTray: Look.trayIcon && trayFound
    onInTrayChanged: if (!inTray && hidden) wake() // nothing else could bring it back
    Binding { target: root.tray; when: root.tray !== null; property: "shown"; value: root.inTray }
    Binding { target: root.tray; when: root.tray !== null; property: "title"; value: root.title }
    Binding {
        target: root.tray
        when: root.tray !== null
        property: "entries"
        value: [
            { name: "show", text: root.shown ? qsTr("Hide mixer") : qsTr("Show mixer") },
            { name: "mini", text: qsTr("Mini window"), enabled: root.ready || root.mini, checked: root.mini },
            { name: "settings", text: qsTr("Settings"), enabled: root.ready },
            {},
            { name: "quit", text: qsTr("Quit") }
        ]
    }
    Connections {
        target: root.tray
        function onActivated() { root.toggleShown(); }
        function onChosen(name: string) {
            if (name === "show")
                root.shown ? root.sleep() : root.wake();
            else if (name === "mini") {
                root.wake();
                root.setMini(!root.mini);
            } else if (name === "settings")
                root.showSettings();
            else if (name === "quit")
                root.quit();
        }
    }
    Binding { target: root.background; when: root.background !== null; property: "on"; value: root.inTray }
    Connections {
        target: root.background
        function onCalled() { root.wake(); }
    }

    readonly property bool shown: visible && visibility !== Window.Minimized
    property bool hidden: false // in the tray
    property int shownAs: Window.Windowed
    property bool quitting: false
    function sleep() {
        endDrags();
        hidden = true;
        visible = false;
    }
    function wake() {
        hidden = false;
        if (!shown) {
            if (shownAs === Window.FullScreen)
                showFullScreen();
            else if (shownAs === Window.Maximized)
                showMaximized();
            else
                showNormal();
        }
        raise();
        requestActivate();
    }
    function toggleShown() { shown && active ? sleep() : wake(); }
    function showSettings() {
        wake();
        setMini(false);
        if (!settings.open)
            settings.toggle();
    }
    function quit() {
        quitting = true;
        Qt.quit();
    }
    onClosing: close => {
        if (!inTray || quitting)
            return;
        close.accepted = false;
        sleep();
    }

    // Whatever goes on in the other view ends, because that is hidden and disabled.
    function showView(name: string) {
        matrixShown = name === "matrix";
        metersShown = name === "meters";
        view.forceActiveFocus(Qt.OtherFocusReason);
    }
    function showMatrix(show: bool) { showView(show ? "matrix" : "mixer"); }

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
    minimumWidth: mini ? Math.ceil(Theme.panelWidth * zoom) : leastWidth
    minimumHeight: mini ? Math.ceil(200 * zoom) : leastHeight
    visible: false
    Component.onCompleted: {
        // The screen may be another than last time.
        const last = memory?.size ?? Qt.size(-1, -1);
        width = Math.max(minimumWidth, Math.min(last.width > 0 ? last.width : width, Screen.width, Screen.desktopAvailableWidth));
        height = Math.max(minimumHeight, Math.min(last.height > 0 ? last.height : height, Screen.height, Screen.desktopAvailableHeight));
        windowedSize = Qt.size(width, height);
        if (memory) {
            for (const row of memory.hiddenRows)
                mixer.rows[row].expanded = false;
            matrixShown = memory.matrix;
            metersShown = memory.meters;
            Mixer.hiddenStrips = memory.hiddenStrips;
        }
        panel.expanded = (memory?.panel ?? true) && (Look.sizing === "scaled" || (memory?.maximized || memory?.fullscreen ? Screen.width : width) >= panelFoldsBelow);
        remembering = true;
        if (memory?.fullscreen) {
            maximizedBefore = memory.maximized;
            showFullScreen();
        } else if (memory?.maximized)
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
        if (memory) {
            Mixer.selectedPair = memory.mix;
            Mixer.stripOutputs = memory.stripOutputs;
        }
        wasReady = true;
    }
    function rememberSize() {
        if (mini || sizeLost && visibility === Window.Windowed)
            return;
        if (visible && visibility === Window.Windowed)
            windowedSize = Qt.size(width, height);
        if (!memory || !remembering || !visible)
            return;
        if (visibility === Window.Windowed)
            memory.size = Qt.size(width, height);
        if (visibility === Window.Windowed || visibility === Window.Maximized)
            memory.maximized = visibility === Window.Maximized;
        if (visibility !== Window.Minimized)
            memory.fullscreen = fullscreen;
    }
    // The size changes just before it is known to be that of a maximized window.
    onWidthChanged: Qt.callLater(rememberSize)
    onHeightChanged: Qt.callLater(rememberSize)
    onVisibilityChanged: {
        if ([Window.Windowed, Window.Maximized, Window.FullScreen].includes(root.visibility))
            shownAs = root.visibility;
        Qt.callLater(rememberSize);
        if (mini) // it may only now have a size of its own
            Qt.callLater(fitMini);
    }
    onMatrixShownChanged: {
        if (matrixShown)
            metersShown = false;
        if (memory && remembering)
            memory.matrix = matrixShown;
    }
    onMetersShownChanged: {
        if (metersShown)
            matrixShown = false;
        if (memory && remembering)
            memory.meters = metersShown;
    }
    Connections {
        target: Mixer
        function onChosenPairChanged() {
            if (root.memory && root.wasReady)
                root.memory.mix = Mixer.chosenPair;
        }
        function onHiddenStripsChanged() {
            if (root.memory && root.remembering)
                root.memory.hiddenStrips = Mixer.hiddenStrips;
        }
        function onStripOutputsChanged() {
            if (root.memory && root.wasReady)
                root.memory.stripOutputs = Mixer.stripOutputs;
        }
    }
    readonly property list<int> hiddenRows: [0, 1, 2].filter(row => !mixer.rows[row].expanded)
    onHiddenRowsChanged: if (memory && remembering) memory.hiddenRows = hiddenRows

    Binding {
        target: Mixer
        property: "metersWanted"
        value: root.visible && root.visibility !== Window.Minimized && !root.matrixShown && !root.mini
    }

    Binding { target: Mixer; property: "perStrip"; value: Look.perStripOutputs }
    Binding { target: Mixer; property: "inputsPostFader"; value: Look.inputsPostFader }
    Binding { target: Mixer; property: "playbacksPostFader"; value: Look.playbacksPostFader }
    Binding { target: Mixer.meters; property: "overSamples"; value: Look.overSamples }
    Binding { target: Mixer.meters; property: "overHoldMs"; value: Look.overHold === "3" ? 3000 : 0 }
    Binding { target: Mixer.meters; property: "holdPeaks"; value: Look.meterHold < 0 }

    // In the matrix, digits are levels.
    Shortcut { sequence: "1"; enabled: !root.matrixShown && !root.mini; onActivated: mixer.toggleRow(0) }
    Shortcut { sequence: "2"; enabled: !root.matrixShown && !root.mini; onActivated: mixer.toggleRow(1) }
    Shortcut { sequence: "3"; enabled: !root.matrixShown && !root.mini; onActivated: mixer.toggleRow(2) }
    Shortcut {
        sequence: "M"
        enabled: root.ready
        onActivated: {
            root.setMini(false);
            root.showMatrix(false);
            mixer.focusFirst();
        }
    }
    Shortcut {
        sequence: "X"
        enabled: root.ready
        autoRepeat: false
        onActivated: root.inFull(() => root.showMatrix(!root.matrixShown))
    }
    Shortcut {
        sequence: "V"
        enabled: root.ready
        autoRepeat: false
        onActivated: root.inFull(() => root.showView(root.metersShown ? "mixer" : "meters"))
    }
    Shortcut {
        sequence: "S" // as in the original hdspmixer
        enabled: root.ready && root.view === mixer && !root.mini
        autoRepeat: false
        onActivated: Look.perStripOutputs = !Look.perStripOutputs
    }
    Shortcut {
        sequence: "Ctrl+,"
        enabled: root.ready
        autoRepeat: false
        onActivated: root.inFull(settings.toggle)
    }
    Shortcut {
        sequence: "F1"
        autoRepeat: false
        onActivated: root.inFull(help.toggle)
    }
    Shortcut {
        sequence: "K"
        autoRepeat: false
        enabled: root.ready
        onActivated: root.inFull(card.toggle)
    }
    Shortcut {
        sequence: "Z"
        autoRepeat: false
        enabled: !root.mini
        onActivated: Look.sizing = Look.sizing === "scaled" ? "traditional" : "scaled"
    }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; enabled: !root.mini; onActivated: root.zoomBy(1) }
    Shortcut { sequence: "Ctrl+-"; enabled: !root.mini; onActivated: root.zoomBy(-1) }
    Shortcut { sequence: "Ctrl+0"; enabled: !root.mini; onActivated: Look.sizing = "traditional" }
    Shortcut {
        sequence: "F11"
        autoRepeat: false
        onActivated: root.inFull(() => root.setFullscreen(!root.fullscreen))
    }

    Shortcut {
        sequence: "N"
        autoRepeat: false
        enabled: root.ready || root.mini
        onActivated: root.setMini(!root.mini)
    }

    // All that there is to see. It has the size that the window would have without a zoom.
    Item {
        id: stage
        objectName: "stage"
        width: root.width / root.zoom
        height: root.height / root.zoom
        scale: root.zoom
        transformOrigin: Item.TopLeft

        // First, so that Shift+Tab goes there from the top.
        LoginQuestion {
            id: loginQuestion
            objectName: "loginQuestion"
            z: 1
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Math.max(implicitHeight, statusBar.height) // all of it
            ready: root.ready && !root.mini
            accent: mixer.accent
            view: root.view
        }

        LearnBar {
            objectName: "learnBar"
            z: 2
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Math.max(implicitHeight, statusBar.height)
            accent: mixer.accent
            view: root.view
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            // If nothing that has the focus wants it.
            Keys.onEscapePressed: event => {
                event.accepted = settings.open || card.open || help.open || loginQuestion.visible || root.fullscreen;
                if ((settings.open || card.open || help.open) && !event.isAutoRepeat)
                    (help.open ? help : card.open ? card : settings).close();
                else if (loginQuestion.visible && !event.isAutoRepeat)
                    loginQuestion.refuse();
                else if (!event.isAutoRepeat)
                    root.setFullscreen(false);
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    visible: root.ready

                    RowLayout {
                        id: header
                        visible: !root.mini
                        Layout.fillWidth: true
                        Layout.preferredHeight: 50
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        spacing: root.tight || Theme.bevel ? 8 : 20

                        Light {
                            z: 1 // above the box
                            Layout.rightMargin: root.tight || Theme.bevel ? 0 : -11
                            Layout.leftMargin: Theme.bevel ? 4 : 0
                            size: Theme.bevel ? 14 : 12
                            color: mixer.accent
                        }
                        Label {
                            id: title
                            objectName: "title"
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pixelSize: 19
                            font.weight: Font.DemiBold
                            text: root.matrixShown ? qsTr("Routing Matrix") : root.metersShown ? qsTr("Meters") : Mixer.perStrip ? qsTr("Per-strip outputs") : qsTr("Mix to %1").arg(Mixer.pairNames[Mixer.selectedPair] ?? "")

                            Box {
                                x: 8 - title.x - header.x
                                y: Math.round((parent.height - height) / 2)
                                width: Math.min(330, title.width - x)
                                height: 38
                            }
                        }
                        HeaderBox {
                            title: root.tight ? "" : qsTr("Master")
                            MasterSwitches { accent: mixer.accent; tight: root.tight }
                        }
                        HeaderBox {
                            visible: !root.tight // the keys still work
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
                        }
                        HeaderBox {
                            title: root.tight ? "" : qsTr("View")
                            ViewSwitch {
                                accent: mixer.accent
                                current: root.matrixShown ? "matrix" : root.metersShown ? "meters" : "mixer"
                                tight: root.tight
                                onChosen: view => root.showView(view)
                            }
                        }
                        ToggleButton {
                            id: cardButton
                            objectName: "card"
                            visible: !root.tight // the status bar still opens it
                            implicitHeight: 28
                            accent: mixer.accent
                            on: card.open
                            text: qsTr("Card")
                            tip: qsTr("Clock, SPDIF and levels of the card (K)")
                            onActivated: card.toggle()
                        }
                        HelpButton {
                            id: helpButton
                            objectName: "help"
                            accent: mixer.accent
                            on: help.open
                            onActivated: help.toggle()
                        }
                        SettingsButton {
                            id: settingsButton
                            objectName: "settings"
                            accent: mixer.accent
                            on: settings.open
                            onActivated: settings.toggle()
                        }
                    }

                    // They always have their size, so that each keeps its scroll position.
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        MixerView {
                            id: mixer
                            objectName: "mixer"
                            anchors.fill: parent
                            anchors.rightMargin: panel.width
                            focus: true
                            visible: root.view === mixer && !root.mini
                            covered: Math.max(settings.overlap(mixer), card.overlap(mixer), help.overlap(mixer))
                            enabled: root.ready && visible
                        }
                        MatrixView {
                            id: matrix
                            objectName: "matrix"
                            anchors.fill: parent
                            anchors.rightMargin: panel.width
                            visible: root.matrixShown && !root.mini
                            covered: Math.max(settings.overlap(matrix), card.overlap(matrix), help.overlap(matrix))
                            enabled: root.ready && visible
                        }
                        MeterView {
                            id: meters
                            objectName: "meters"
                            anchors.fill: parent
                            anchors.rightMargin: panel.width
                            mixer: mixer
                            canDraw: root.canDraw
                            visible: root.metersShown && !root.mini
                            covered: Math.max(settings.overlap(meters), card.overlap(meters), help.overlap(meters))
                            enabled: root.ready && visible
                        }
                        // Beside the panel, so that it hides none of it, and Talk can be reached.
                        SettingsPage {
                            id: settings
                            objectName: "settingsPage"
                            anchors.right: panel.left
                            height: parent.height
                            accent: mixer.accent
                            usable: root.ready
                            opener: settingsButton
                            fullscreen: root.fullscreen
                            trayFound: root.trayFound
                            onFullscreenWanted: on => root.setFullscreen(on)
                            onOpened: {
                                card.close();
                                help.close();
                            }
                            view: root.view
                        }
                        CardPage {
                            id: card
                            objectName: "cardPage"
                            anchors.right: panel.left
                            height: parent.height
                            accent: mixer.accent
                            usable: root.ready
                            opener: cardButton
                            onOpened: {
                                settings.close();
                                help.close();
                            }
                            view: root.view
                        }
                        ControlPanel {
                            id: panel
                            objectName: "panel"
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: root.mini ? parent.width : implicitWidth
                            mini: root.mini
                            onMiniWanted: on => root.setMini(on)
                            enabled: root.ready
                            accent: mixer.accent
                            mixer: mixer
                            mixerShown: root.view === mixer
                            onRecalling: root.endDrags()
                            // In a narrow window it is no choice for wide ones.
                            onExpandedChanged: if (root.memory && root.remembering && !root.mini && root.width >= root.panelFoldsBelow) root.memory.panel = expanded
                        }
                    }
                }

                MessageView {
                    objectName: "message"
                    anchors.fill: parent
                    visible: !root.ready
                    readonly property string calm: qsTr("The current card settings remain active.")
                    readonly property list<string> texts: Mixer.connected
                            ? [qsTr("No sound card"), Mixer.warnings.length > 0 ? Mixer.warnings.join("\n") : qsTr("Searching for a card."), ""]
                        : Mixer.lastError !== "" ? [qsTr("Mixer service unavailable"), Mixer.lastError, ""]
                        : Launcher.starting ? [qsTr("Starting the mixer service"), calm, ""]
                        : Launcher.problem !== "" ? [qsTr("Unable to start the mixer service"), Launcher.problem, qsTr("Retry")]
                        : root.wasReady ? [qsTr("The mixer service has stopped"), calm, qsTr("Restart service")]
                        : [qsTr("Waiting for the mixer service"), calm + " " + qsTr("The mixer is displayed when hdspmixerd is running."), qsTr("Start service")]
                    title: texts[0]
                    reason: texts[1]
                    action: Launcher.canStart ? texts[2] : ""
                    onActed: Launcher.start()
                }
                // In the place of the settings, but also there without a mixer.
                HelpPage {
                    id: help
                    objectName: "helpPage"
                    anchors.right: parent.right
                    anchors.rightMargin: root.ready ? panel.width : 0
                    anchors.top: parent.top
                    anchors.topMargin: root.ready ? header.height : 0
                    anchors.bottom: parent.bottom
                    accent: mixer.accent
                    opener: helpButton
                    view: root.view
                    onOpened: {
                        settings.close();
                        card.close();
                    }
                }
            }

            StatusBar {
                id: statusBar
                objectName: "statusBar"
                Layout.fillWidth: true
                ready: root.ready
                compact: root.mini
                onCardRequested: root.inFull(card.toggle)
                readout: root.matrixShown && !root.mini ? matrix.readout : ""
                notice: matrix.canDraw ? "" : qsTr("Meters and matrix unavailable: an OpenGL or Vulkan graphics driver is required.")
                hints: root.mini ? [] : root.matrixShown ? [
                    qsTr("Click a cell to toggle 0 dB / off"),
                    qsTr("Drag, scroll or type to set the level"),
                    qsTr("Shift: fine adjustment"),
                    qsTr("X: mixer")
                ] : root.metersShown ? [
                    qsTr("Click a meter to reset peaks and overs"),
                    qsTr("1, 2, 3: show or hide a row"),
                    qsTr("V: mixer")
                ] : [
                    Mixer.perStrip ? qsTr("Click the output below a strip to select another") : qsTr("Click an output to edit its mix"),
                    Look.faderDoubleClick ? qsTr("Double-click a fader to set 0 dB, or a name to rename it") : qsTr("Double-click a name to rename it"),
                    qsTr("Shift: fine adjustment"),
                    qsTr("1, 2, 3: show or hide a row"),
                    qsTr("X: matrix")
                ]
            }
        }

        Tip {
            anchors.fill: parent
        }
    }
}
