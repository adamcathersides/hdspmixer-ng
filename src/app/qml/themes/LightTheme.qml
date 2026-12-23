// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A desk in daylight: aluminium, white caps, and meters behind dark glass.
ThemeValues {
    name: "light"
    title: qsTr("Light")

    ground: "#d5d9dd"
    well: "#c6cbd1"
    strip: "#f3f4f6"
    raised: "#e1e5e9"
    hovered: "#d3d9df"
    line: "#aab2ba"
    popup: "#ffffff"
    popupHover: "#dfe5ec"
    popupLine: "#a3abb4"
    outputsGround: "#bac0c7"
    outputStrip: "#e3e6ea"
    panel: "#bac0c7"
    page: "#f3f4f6"
    statusBar: "#c6cbd1"
    badge: "#c3cad1"
    badgeInk: "#191d22"
    split: "#d5d9dd"
    outputSplit: "#bac0c7"
    stripLine: "#30505a66"
    buttonLine: "#bcc3ca"
    shadow: "#38202830"
    scrollBar: "#8d959e"
    crosshair: "#12000000"

    ink: "#191d22"
    dim: "#434a52"
    faint: "#59616a"
    selectedFaint: "#434a52"
    accentInk: "#000000"
    panelInk: "#59616a"
    error: "#9c1a0b"
    warning: "#624300"

    mute: "#cf3420"
    muteInk: "#ffffff"
    solo: "#f7be1e"
    soloInk: "#2a1d00"
    muteIdle: "#cf3420"
    muteIdleInk: "#ffffff"
    soloIdle: "#f7be1e"
    soloIdleInk: "#2a1d00"
    monitorInk: "#ffffff"
    monitorOn: "#191d22"
    groupOn: "#c3cad1"
    groupInk: "#191d22"
    chosen: "#ffffff"
    chosenInk: "#191d22"
    switchOn: "#59616a"
    switchKnob: "#ffffff"
    ready: "#1f8f5c"
    selectedTint: 0.24
    selectedHotTint: 0.36
    selectedLine: 1
    selectedOutset: 0

    capTop: "#ffffff"
    capAbove: "#eceef0"
    capBelow: "#d9dde1"
    capBottom: "#eff1f3"
    capLine: "#8b939c"
    capHover: "#000000"
    capMark: "#8b939c"
    ticks: "transparent"
    grooveTint: 1.0
    grooveWidth: 4
    groove: "#c6cbd1"
    grooveEdge: "transparent"
    panMark: "transparent"
    levelGround: "transparent"
    levelInk: "#191d22"
    levelOff: "#59616a"

    stripRadius: 6
    buttonRadius: 3
    capRadius: 3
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
    hues: ["#2a85ee", "#a166f3", "#ec4f17", "#31957e", "#db5494", "#6f9038", "#af7b32",
        "#608aa9", "#8d7cba", "#3d90a4", "#bf6f6f", "#619062", "#858585"]

    meter: MeterColors {
        well: "#1c2024"
        unlit: "#2b3036"
        low: "#29b877"
        mid: "#4fdc98"
        high: "#ffd23f"
        top: "#ff5a41"
        bands: false
        line: "#ffffff"
        over: "#ff5a41"
    }

    matrix: MatrixColors {
        empty: "#e8eaed"
        weak: "#e8eaed"
        weakest: 0.34
        ink: "#000000"
        silencedInk: "#191d22"
        hatch: "#8cffffff"
        shade: "#2cffffff"
    }
}
