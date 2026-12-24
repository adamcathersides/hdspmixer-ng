// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A part of a SidePage, with its title.
Column {
    id: root

    property alias title: heading.text

    width: parent?.width ?? 0
    spacing: 12

    SectionTitle {
        id: heading
        section: root
        font.pixelSize: Theme.largeFontSize
        font.weight: Font.DemiBold
    }
}
