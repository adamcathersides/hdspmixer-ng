// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The eight snapshots.
PanelSection {
    id: root

    readonly property alias menu: menu
    signal menuUsed(Item entry, real x, real y) // see PopupMenu; also an answer to a question
    signal recalling // right after this
    signal grown(Item row) // it needs more room

    title: qsTr("Snapshots")
    onVisibleChanged: if (!visible) menu.close()
    onEnabledChanged: if (!enabled) menu.close()

    Column {
        id: column
        width: root.width
        spacing: 2

        Repeater {
            id: rows
            model: Mixer.snapshots
            SnapshotRow {
                id: row
                objectName: "snapshot" + (index + 1)
                width: root.width
                accent: root.accent
                onRecalling: root.recalling()
                onAnswered: (button, x, y) => root.menuUsed(button, x, y)
                onMenuRequested: (x, y) => menu.openFor(row, x, y)
                onStepped: by => rows.itemAt(index + by)?.forceActiveFocus(Qt.TabFocusReason)
                onGrown: {
                    column.forceLayout();
                    root.forceLayout();
                    root.grown(row);
                }
            }
        }
    }
    SnapshotMenu {
        id: menu
        onUsed: (entry, x, y) => root.menuUsed(entry, x, y)
    }
}
