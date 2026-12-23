// SPDX-License-Identifier: GPL-2.0-or-later
// The window of the tests of the strips.
import QtQuick
import Hdspmixer

Item {
    property alias mixer: view

    width: 1700
    height: 1000

    MixerView {
        id: view
        width: 1700
        height: 1000
    }
}
