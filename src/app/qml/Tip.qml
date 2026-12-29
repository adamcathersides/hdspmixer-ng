// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Draws Tips. Fills the window, above everything else.
Item {
    id: root

    // The item may be in another window.
    readonly property bool wanted: Tips.visible && Tips.item?.Window.window === root.Window.window

    Rectangle {
        id: box

        readonly property point at: {
            const about = Tips.item;
            if (!root.wanted || !about)
                return Qt.point(0, 0);
            const p = about.mapToItem(root, about.width / 2, 0);
            const below = p.y + about.height + 6;
            return Qt.point(Math.max(6, Math.min(p.x - width / 2, root.width - width - 6)),
                            below + height + 6 < root.height ? below : p.y - height - 6);
        }

        objectName: "tip"
        x: Math.round(at.x)
        y: Math.round(at.y)
        width: label.width + 18
        height: label.height + 12
        radius: Theme.focusRadius
        color: Theme.popup
        border.color: Theme.popupLine
        opacity: root.wanted ? 1 : 0
        visible: opacity > 0

        Behavior on opacity { NumberAnimation { duration: Theme.transition } }

        Label {
            id: label
            x: 9
            y: 6
            width: Math.min(implicitWidth, 420)
            wrapMode: Text.Wrap
            text: Tips.text
        }
    }
}
