// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The same turned round, see SolarizedDarkTheme.
ThemeValues {
    name: "solarizedLight"
    title: qsTr("Solarized light")

    ground: "#eee8d5"
    well: "#ddd6c1"
    strip: "#fdf6e3"
    raised: "#f1ead6"
    hovered: "#e2dbc6"
    line: "#b8b8a8"
    popup: "#fdf6e3"
    popupHover: "#e8e1cd"
    popupLine: "#93a1a1"
    outputsGround: "#ddd6c1"
    outputStrip: "#f5eedb"
    panel: "#ddd6c1"
    page: "#fdf6e3"
    statusBar: "#ddd6c1"
    badge: "#d5cfbb"
    badgeInk: "#073642"
    split: "#eee8d5"
    outputSplit: "#ddd6c1"
    stripLine: "transparent"
    buttonLine: "#d5cfbb"
    shadow: "transparent"
    scrollBar: "#93a1a1"
    crosshair: "#18586e75"

    ink: "#073642"
    dim: "#415a62"
    faint: "#4c636b"
    selectedFaint: "#2f4d56"
    accentInk: "#000000"
    panelInk: "#4c636b"
    error: "#a81d1a"
    warning: "#6b4f00"

    mute: "#dc322f"
    muteInk: "#ffffff"
    solo: "#b58900"
    soloInk: "#000000"
    muteIdle: "#dc322f"
    muteIdleInk: "#ffffff"
    soloIdle: "#b58900"
    soloIdleInk: "#000000"
    monitorInk: "#fdf6e3"
    monitorOn: "#073642"
    groupOn: "#d5cfbb"
    groupInk: "#073642"
    chosen: "#fdf6e3"
    chosenInk: "#073642"
    switchOn: "#586e75"
    switchKnob: "#fdf6e3"
    ready: "#859900"
    selectedTint: 0.24
    selectedHotTint: 0.32
    selectedLine: 1
    selectedOutset: 0

    capTop: "#0b3f4c"
    capAbove: "#0b3f4c"
    capBelow: "#073642"
    capBottom: "#073642"
    capLine: "transparent"
    capHover: "#808080"
    capMark: "#93a1a1"
    ticks: "transparent"
    grooveTint: 1.0
    grooveWidth: 4
    groove: "#ddd6c1"
    grooveEdge: "transparent"
    panMark: "transparent"
    levelGround: "transparent"
    levelInk: "#073642"
    levelOff: "#4c636b"

    stripRadius: 3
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
    hues: ["#268bd2", "#6c71c4", "#cb4b16", "#2aa198", "#d33682", "#859900", "#b58900",
        "#6798b5", "#8089b2", "#2896b5", "#b86a68", "#6f9f5a", "#839496"]

    meter: MeterColors {
        well: "#073642"
        unlit: "#0f3f4b"
        low: "#859900"
        mid: "#b58900"
        high: "#cb4b16"
        top: "#dc322f"
        bands: true
        line: "#fdf6e3"
        over: "#dc322f"
    }

    matrix: MatrixColors {
        empty: "#f5eedb"
        weak: "#f5eedb"
        weakest: 0.34
        ink: "#000000"
        silencedInk: "#073642"
        hatch: "#8cfdf6e3"
        shade: "#2cfdf6e3"
    }
}
