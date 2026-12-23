// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// What Theme.cap describes. Nothing lies over anything else, so that it also looks
// right in a dimmed strip.
Item {
    id: root

    Rectangle {
        width: root.width
        height: 1
        color: Theme.cap?.light ?? "transparent"
    }
    Rectangle {
        y: 1
        width: 1
        height: root.height - 1
        color: Theme.cap?.light ?? "transparent"
    }
    Rectangle {
        x: 1
        y: root.height - 1
        width: root.width - 1
        height: 1
        color: Theme.cap?.shade ?? "transparent"
    }
    Rectangle {
        x: root.width - 1
        y: 1
        width: 1
        height: root.height - 2
        color: Theme.cap?.shade ?? "transparent"
    }
    Rectangle {
        x: 1
        y: 1
        width: root.width - 2
        height: root.height - 2
        gradient: Theme.cap?.face ?? null
    }
    Rectangle {
        x: 1
        y: 1
        width: 1
        height: root.height - 2
        color: Theme.cap?.innerLight ?? "transparent"
    }
    Rectangle {
        x: root.width - 2
        y: 1
        width: 1
        height: root.height - 2
        color: Theme.cap?.innerShade ?? "transparent"
    }
}
