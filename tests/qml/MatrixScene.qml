// SPDX-License-Identifier: GPL-2.0-or-later
// The window of the tests of the matrix.
import QtQuick
import Hdspmixer

Item {
    property alias view: view
    property alias elsewhere: elsewhere

    width: 1300
    height: 700

    MatrixView {
        id: view
        canDraw: true // the tests look at what happens, not at the picture
        width: 1300
        height: 700
    }
    // Somewhere else in the window
    Rectangle {
        id: elsewhere
        y: 690
        width: 20
        height: 10
        MouseArea {
            anchors.fill: parent
            onPressed: parent.forceActiveFocus(Qt.MouseFocusReason)
        }
    }
}
