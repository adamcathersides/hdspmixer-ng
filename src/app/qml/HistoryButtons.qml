// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Undo and redo, for all that the service remembers, whoever did it.
Row {
    id: root

    property color accent: Theme.ink
    property bool usable: true // also for the keys
    signal undoRequested
    signal redoRequested

    spacing: 6

    // Also when nothing is known to be there: an edit may be on its way.
    Shortcut { sequence: "Ctrl+Z"; enabled: root.usable; onActivated: root.undoRequested() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: root.usable; onActivated: root.redoRequested() }

    component Arrow: ToggleButton {
        id: arrow
        // If not, it looks and acts disabled. But the keyboard and a right-click get to
        // it, for its menu.
        property bool possible: false
        required property string path
        required property string reason // if it is not possible
        property bool forward: false
        implicitWidth: Theme.bevel ? 30 : 34
        implicitHeight: Theme.bevel ? 22 : 28
        hoverEnabled: possible
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.checkable: false
        Accessible.name: text
        Accessible.description: possible ? "" : reason
        LearnArea { path: arrow.path }
        contentItem: Item {
            Canvas {
                id: canvas
                readonly property color ink: !arrow.possible ? Theme.faint : arrow.hovered ? Theme.ink : Theme.dim
                anchors.centerIn: parent
                width: 18
                height: 16
                opacity: arrow.possible ? 1 : 0.45
                transform: Scale { origin.x: 9; xScale: arrow.forward ? -1 : 1 }
                onInkChanged: requestPaint()
                onPaint: {
                    const c = getContext("2d");
                    c.reset();
                    c.strokeStyle = ink;
                    c.lineWidth = 1.8;
                    c.lineCap = c.lineJoin = "round";
                    c.beginPath();
                    c.moveTo(6, 1.5);
                    c.lineTo(2.5, 5);
                    c.lineTo(6, 8.5);
                    c.moveTo(2.5, 5);
                    c.lineTo(11, 5);
                    c.arc(11, 9.5, 4.5, -Math.PI / 2, Math.PI / 2, false);
                    c.lineTo(6, 14);
                    c.stroke();
                }
            }
        }
    }
    Arrow {
        objectName: "undo"
        path: "/undo"
        text: qsTr("Undo")
        reason: qsTr("Nothing to undo")
        tip: qsTr("Undo (Ctrl+Z)")
        possible: Mixer.canUndo
        onActivated: if (possible) root.undoRequested()
    }
    Arrow {
        objectName: "redo"
        path: "/redo"
        text: qsTr("Redo")
        reason: qsTr("Nothing to redo")
        tip: qsTr("Redo (Ctrl+Shift+Z)")
        possible: Mixer.canRedo
        forward: true
        onActivated: if (possible) root.redoRequested()
    }
}
