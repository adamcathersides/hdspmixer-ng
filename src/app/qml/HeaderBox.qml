// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

// Holds a part of the window's header, in a box with a title in themes that have such.
Item {
    id: root

    property string title
    default property alias content: row.data

    implicitWidth: row.implicitWidth + (Theme.bevel ? 20 : 0)
    implicitHeight: Theme.bevel ? 38 : row.implicitHeight

    Box { anchors.fill: parent }
    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 12
        Label {
            visible: Theme.bevel !== null && text !== ""
            font.weight: Font.DemiBold
            text: root.title
        }
    }
}
