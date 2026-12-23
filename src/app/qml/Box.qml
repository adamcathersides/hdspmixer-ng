// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// Goes behind what belongs together, in themes with raised edges.
Loader {
    id: root

    property color face: Theme.ground

    z: -1
    active: Theme.bevel !== null
    sourceComponent: Bevel {
        radius: 4
        line: Theme.bevel?.boxLine ?? "transparent"
        light: Theme.bevel?.boxLight ?? "transparent"
        shade: Theme.bevel?.boxShade ?? "transparent"
        face: root.face
    }
}
