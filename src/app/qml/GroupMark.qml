// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Makes a strip, or its name in the matrix, stand out if it is in ShownGroup.
Rectangle {
    property StripData strip
    property StripData partner: null // if the strip shows both

    objectName: "groupMark"
    anchors.fill: parent
    visible: ShownGroup.group >= 0 && (ShownGroup.has(strip) || ShownGroup.has(partner))
    radius: Theme.groupMarkRadius
    color: Qt.alpha(Theme.groupMark, 0.1)
    border.color: Theme.groupMark
    border.width: 2
}
