// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Ethan Schoonover's palette. Flat, and each of the two has the caps of the other's
// ground.
ThemeValues {
    name: "solarizedDark"
    title: qsTr("Solarized dark")

    ground: "#002b36"
    well: "#001f27"
    strip: "#073642"
    raised: "#0a3d49"
    hovered: "#15495a"
    line: "#586e75"
    popup: "#073642"
    popupHover: "#15495a"
    popupLine: "#586e75"
    outputsGround: "#00212a"
    outputStrip: "#042f3a"
    panel: "#00212a"
    page: "#073642"
    statusBar: "#001f27"
    badge: "#1d4a55"
    badgeInk: "#eee8d5"
    split: "#002b36"
    outputSplit: "#00212a"
    stripLine: "transparent"
    buttonLine: "#1d4a55"
    shadow: "transparent"
    scrollBar: "#586e75"
    crosshair: "#1493a1a1"

    ink: "#eee8d5"
    dim: "#a3aeac"
    faint: "#93a1a1"
    selectedFaint: "#eee8d5"
    accentInk: "#000000"
    panelInk: "#93a1a1"
    error: "#ff7a70"
    warning: "#d9a514"

    mute: "#dc322f"
    muteInk: "#ffffff"
    solo: "#b58900"
    soloInk: "#000000"
    muteIdle: "#dc322f"
    muteIdleInk: "#ffffff"
    soloIdle: "#b58900"
    soloIdleInk: "#000000"
    monitorInk: "#001f27"
    monitorOn: "#eee8d5"
    groupOn: "#1d4a55"
    groupInk: "#eee8d5"
    chosen: "#586e75"
    chosenInk: "#ffffff"
    switchOn: "#586e75"
    switchKnob: "#eee8d5"
    ready: "#859900"
    selectedTint: 0.24
    selectedHotTint: 0.32
    selectedLine: 1
    selectedOutset: 0

    capTop: "#eee8d5"
    capAbove: "#eee8d5"
    capBelow: "#ddd6c1"
    capBottom: "#ddd6c1"
    capLine: "transparent"
    capHover: "#808080"
    capMark: "#93a1a1"
    ticks: "transparent"
    grooveTint: 1.0
    grooveWidth: 4
    groove: "#001f27"
    grooveEdge: "transparent"
    panMark: "transparent"
    levelGround: "transparent"
    levelInk: "#eee8d5"
    levelOff: "#93a1a1"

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
        well: "#001f27"
        unlit: "#0b3b47"
        low: "#859900"
        mid: "#b58900"
        high: "#cb4b16"
        top: "#dc322f"
        bands: true
        line: "#fdf6e3"
        over: "#dc322f"
    }

    matrix: MatrixColors {
        empty: "#073642"
        weak: "#839496"
        weakest: 0.25
        ink: "#000000"
        silencedInk: "#fdf6e3"
        hatch: "#77002b36"
        shade: "#38002b36"
    }
}
