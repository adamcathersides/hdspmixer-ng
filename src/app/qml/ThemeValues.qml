// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// What makes a theme. Each has to give every value that is required here; the others are
// what most themes have. Theme hands out those of the chosen one.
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
    required property color outputsGround // also of the control panel
    required property color outputStrip
    property color page: strip // the settings
    property color statusBar: well
    required property color badge
    property color badgeInk: ink
    // Between two neighbours
    property color split: ground
    property color outputSplit: outputsGround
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
    required property color panelInk // titles and units in the control panel
    required property color error
    required property color warning

    // --- States

    required property color mute
    required property color muteInk
    required property color solo
    required property color soloInk
    // The same while the master switch keeps them from doing anything
    required property color muteIdle
    required property color muteIdleInk
    required property color soloIdle
    required property color soloIdleInk
    // Dim, mono and speaker B while they are on
    property color monitorOn: ink
    required property color monitorInk
    property color groupOn: badge // a group that is in use
    property color groupInk: badgeInk
    required property color chosen // one of several
    required property color chosenInk
    required property color switchOn
    required property color switchKnob
    required property color ready
    // Of its hue in what belongs to the selected output
    required property real selectedTint
    required property real selectedHotTint
    required property int selectedLine // around it, or 0
    property int selectedOutset: 0 // how far that is outside of it, up to 2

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
    property int grooveWidth: 4
    property color groove: well
    property color grooveEdge: "transparent" // its right half, or transparent
    property color panMark: "transparent" // the accent if transparent
    // The level below it
    property color levelGround: "transparent"
    property color levelInk: ink
    property color levelOff: faint

    // --- Shapes

    required property int stripRadius
    required property int buttonRadius
    required property int capRadius
    property bool square: false // no round corners on displays, lights and badges
    property int meterWidth: 0 // or 0: what the strip has room for
    property int meterGap: 2 // between the two of a stereo strip
    // Each of these is null in a theme that has none.
    property BevelValues bevel: null // raised edges of buttons and boxes
    property PlateValues plate: null // names stand on plates
    property CapValues cap: null // a fader cap of its own shape

    // --- Text

    property string font: "Medium" // its file
    property string strongFont: "SemiBold"
    property int strongWeight: Font.DemiBold // of names and of what is on buttons
    property int controlFontSize: 13 // on them

    // One for each output pair, over and over. The same place has about the same
    // hue in every theme.
    required property list<color> hues

    required property MeterColors meter
    required property MatrixColors matrix
}
