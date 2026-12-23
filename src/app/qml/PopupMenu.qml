// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// A menu for a right-click, to be filled with MenuEntry and the like.
T.Menu {
    id: root

    signal used(Item entry, real x, real y) // where it was clicked

    // Qt 6.8 leaves the focus with the bare window when a menu closes.
    property Item before: null
    onAboutToShow: before = parent.Window.activeFocusItem
    onClosed: {
        const at = parent?.Window.activeFocusItem ?? null;
        if (!at || at === parent.Window.contentItem)
            before?.forceActiveFocus(Qt.PopupFocusReason);
        before = null;
    }

    // The click that closes it does nothing else.
    modal: true
    dim: false
    margins: 4
    padding: 5
    contentWidth: 190
    implicitWidth: contentWidth + 2 * padding
    implicitHeight: contentHeight + 2 * padding
    background: Rectangle {
        color: Theme.popup
        border.color: Theme.popupLine
        radius: Theme.popupRadius
        Box {
            anchors.fill: parent
            face: Theme.popup
        }
    }
    contentItem: ListView {
        implicitHeight: contentHeight
        model: root.contentModel
        currentIndex: root.currentIndex
        interactive: false
    }
}
