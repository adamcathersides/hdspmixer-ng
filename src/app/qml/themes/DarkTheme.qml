// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// The look it has had from the start: graphite, with colour for what is on.
ThemeValues {
    name: "dark"
    title: qsTr("Dark")

    ground: "#202327"
    well: "#15171a"
    strip: "#2a2e33"
    raised: "#31363c"
    hovered: "#3a4047"
    line: "#3b4148"
    popup: "#3a4047"
    popupHover: "#525a63"
    popupLine: "#555d66"
    outputsGround: "#1a1c20"
    outputStrip: "#24272b"
    panel: "#1a1c20"
    page: "#2a2e33"
    statusBar: "#15171a"
    badge: "#4b535c"
    badgeInk: "#eceae4"
    split: "#202327"
    outputSplit: "#1a1c20"
    stripLine: "transparent"
    buttonLine: "transparent"
    shadow: "#50000000"
    scrollBar: "#4a515a"
    crosshair: "#0effffff"

    ink: "#eceae4"
    dim: "#a3aab2"
    faint: "#8f979f"
    selectedFaint: "#bdc4cc"
    accentInk: "#15171a"
    panelInk: "#8f979f"
    error: "#ef5b45"
    warning: "#f5c84c"

    mute: "#ef5b45"
    muteInk: "#1b0906"
    solo: "#f5c84c"
    soloInk: "#231a00"
    muteIdle: "#ef5b45"
    muteIdleInk: "#1b0906"
    soloIdle: "#f5c84c"
    soloIdleInk: "#231a00"
    monitorInk: "#15171a"
    monitorOn: "#eceae4"
    groupOn: "#4b535c"
    groupInk: "#eceae4"
    chosen: "#31363c"
    chosenInk: "#eceae4"
    switchOn: "#737c86"
    switchKnob: "#eceae4"
    ready: "#4cc38a"
    selectedTint: 0.22
    selectedHotTint: 0.34
    selectedLine: 0
    selectedOutset: 0

    capTop: "#59616a"
    capAbove: "#454c54"
    capBelow: "#3a4047"
    capBottom: "#4b525a"
    capLine: "transparent"
    capHover: "#ffffff"
    capMark: "#7b838b"
    ticks: "transparent"
    grooveTint: 0.75
    grooveWidth: 4
    groove: "#15171a"
    grooveEdge: "transparent"
    panMark: "transparent"
    levelGround: "transparent"
    levelInk: "#eceae4"
    levelOff: "#8f979f"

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
    hues: ["#7ab8ff", "#c9a2ff", "#ff9f7d", "#5fd6bb", "#f29bc4", "#a9cf6a", "#e3b77a",
        "#8fb0c9", "#b4a7d6", "#7fc7d9", "#d99b9b", "#9fc3a0", "#b8b8b8"]

    meter: MeterColors {
        well: "#15171a"
        unlit: "#22262a"
        low: "#2fa572"
        mid: "#4cc38a"
        high: "#e6c34a"
        top: "#ef5b45"
        bands: false
        line: "#eceae4"
        over: "#ef5b45"
    }

    matrix: MatrixColors {
        empty: "#282c31"
        weak: "#282c31"
        weakest: 0.38
        ink: "#0f1114"
        silencedInk: "#eceae4"
        hatch: "#77000000"
        shade: "#22000000"
    }
}
