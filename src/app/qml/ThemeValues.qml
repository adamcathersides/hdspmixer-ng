// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// What makes a theme. Each has to give every value; Theme hands out those of the
// chosen one.
QtObject {
    required property string name // for Look
    required property string title

    // --- Areas

    required property color ground
    required property color well // what is let into them
    required property color strip
    required property color raised // buttons
    required property color hovered
    required property color line
    required property color popup
    required property color popupHover
    required property color popupLine
    required property color outputsGround
    required property color outputStrip
    required property color badge // under ink
    // Between two neighbours
    required property color split
    required property color outputSplit
    // Around them; none if transparent
    required property color stripLine
    required property color buttonLine
    required property color shadow
    required property color scrollBar
    required property color crosshair // over the cells of the matrix

    // --- Text

    required property color ink
    required property color dim
    required property color faint
    required property color selectedFaint // the same on the selected output
    required property color accentInk // on an output's hue
    required property color error
    required property color warning

    // --- States

    required property color mute
    required property color muteInk
    required property color solo
    required property color soloInk
    required property color monitorInk // on ink
    required property color chosen // one of several
    required property color chosenInk
    required property color switchOn
    required property color switchKnob
    required property color ready
    // Of its hue in what belongs to the selected output
    required property real selectedTint
    required property real selectedHotTint
    required property int selectedLine // around it, or 0

    // --- Faders

    // The cap, from the top down: the edges, and next to the mark in the middle
    required property color capTop
    required property color capAbove
    required property color capBelow
    required property color capBottom
    required property color capLine
    required property color capHover
    required property color capMark // at off
    required property color ticks // of its scale
    required property real grooveTint // of the hue below the cap
    required property int grooveWidth
    // The level below it
    required property color levelGround
    required property color levelInk

    // --- Shapes

    required property int stripRadius
    required property int buttonRadius
    required property int capRadius

    // One for each output pair, over and over. The same place has about the same
    // hue in every theme.
    required property list<color> hues

    required property MeterColors meter
    required property MatrixColors matrix
}
