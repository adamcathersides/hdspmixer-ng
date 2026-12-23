// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A small ribbed cap, with the marks of the scale beside it rather than under it.
QtObject {
    required property int width
    required property Gradient face
    // Its edges: above and left, below and right, and next to those within the face
    required property color light
    required property color shade
    required property color innerLight
    required property color innerShade
    // The marks begin this far to the left of the line.
    required property int marksLeft
    required property int marksWidth
}
