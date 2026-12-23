// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Outlines on black instead of shades, and full colours.
ThemeValues {
    name: "contrast"
    title: qsTr("High contrast")

    ground: "#000000"
    well: "#262626"
    strip: "#000000"
    raised: "#1c1c1c"
    hovered: "#3a3a3a"
    line: "#a0a0a0"
    popup: "#101010"
    popupHover: "#3a3a3a"
    popupLine: "#ffffff"
    outputsGround: "#000000"
    outputStrip: "#000000"
    panel: "#000000"
    page: "#000000"
    statusBar: "#262626"
    badge: "#565656"
    badgeInk: "#ffffff"
    split: "#5c5c5c"
    outputSplit: "#5c5c5c"
    stripLine: "#8c8c8c"
    buttonLine: "#8c8c8c"
    shadow: "transparent"
    scrollBar: "#b0b0b0"
    crosshair: "#30ffffff"

    ink: "#ffffff"
    dim: "#dcdcdc"
    faint: "#bcbcbc"
    selectedFaint: "#dcdcdc"
    accentInk: "#000000"
    panelInk: "#bcbcbc"
    error: "#ff9c8c"
    warning: "#ffe600"

    mute: "#ff6f57"
    muteInk: "#000000"
    solo: "#ffe600"
    soloInk: "#000000"
    muteIdle: "#ff6f57"
    muteIdleInk: "#000000"
    soloIdle: "#ffe600"
    soloIdleInk: "#000000"
    monitorInk: "#000000"
    monitorOn: "#ffffff"
    groupOn: "#565656"
    groupInk: "#ffffff"
    chosen: "#ffffff"
    chosenInk: "#000000"
    switchOn: "#8c8c8c"
    switchKnob: "#ffffff"
    ready: "#00e676"
    selectedTint: 0.28
    selectedHotTint: 0.38
    selectedLine: 3
    selectedOutset: 0

    capTop: "#000000"
    capAbove: "#000000"
    capBelow: "#000000"
    capBottom: "#000000"
    capLine: "#ffffff"
    capHover: "#ffffff"
    capMark: "#ffffff"
    ticks: "transparent"
    grooveTint: 1.0
    grooveWidth: 6
    groove: "#262626"
    grooveEdge: "transparent"
    panMark: "transparent"
    levelGround: "transparent"
    levelInk: "#ffffff"
    levelOff: "#bcbcbc"

    stripRadius: 2
    buttonRadius: 2
    capRadius: 2
    square: false
    meterWidth: 0
    meterGap: 2
    peakBoxes: false
    bevel: null
    plate: null
    cap: null

    font: "Medium"
    strongFont: "SemiBold"
    strongWeight: Font.DemiBold
    controlFontSize: 13
    hues: ["#88c0ff", "#cfacff", "#ffa586", "#1cd4aa", "#ff9ecc", "#90ce29", "#f1af54",
        "#9dc0da", "#c2b5e4", "#60c9e4", "#e9acac", "#98c799", "#bcbcbc"]

    meter: MeterColors {
        well: "#1c1c1c"
        unlit: "#363636"
        low: "#00e676"
        mid: "#00e676"
        high: "#ffe600"
        top: "#ff5a45"
        bands: true
        line: "#ffffff"
        over: "#ff5a45"
    }

    matrix: MatrixColors {
        empty: "#1c1c1c"
        weak: "#1c1c1c"
        weakest: 0.8
        ink: "#000000"
        silencedInk: "#ffffff"
        hatch: "#b0000000"
        shade: "#58000000"
    }
}
