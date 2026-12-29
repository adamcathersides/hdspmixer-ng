// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// A menu for a right-click, to be filled with MenuEntry and the like.
T.Menu {
    id: root

    signal used(Item entry, real x, real y) // where it was clicked

    // Qt before 6.10 gives the focus to nobody when the menu closes, and then no key works.
    // So it goes back to the outermost scope that had it, which knows its own place: what
    // had it may show another channel by now.
    property Item window // its content item
    property Item scope
    onAboutToShow: {
        window = parent?.Window.contentItem ?? null;
        scope = null;
        for (let i = parent?.Window.activeFocusItem ?? null; i && i !== window; i = i.parent)
            if (i.focus)
                scope = i;
    }
    onClosed: {
        const now = window?.Window.activeFocusItem ?? null;
        if (scope && (!now || now === window))
            scope.forceActiveFocus(Qt.PopupFocusReason);
        scope = null;
    }

    // The click that closes it does nothing else.
    modal: true
    dim: false
    margins: 4
    // It is not in the window's stage, but above it.
    scale: parent?.Window.window?.zoom ?? Theme.zoom
    transformOrigin: T.Popup.TopLeft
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
