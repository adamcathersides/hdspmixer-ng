// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// After the original hdspmixer: slate, black displays with green digits, metal
// caps on a scale, and lights in green, yellow and red.
ThemeValues {
    name: "classic"
    title: qsTr("Classic")

    ground: "#595966"
    well: "#000000"
    strip: "#2e3038"
    raised: "#474752"
    hovered: "#616176"
    line: "#737384"
    popup: "#3d3d46"
    popupHover: "#616176"
    popupLine: "#8a8aa0"
    outputsGround: "#474752"
    outputStrip: "#2e3038"
    badge: "#616176"
    split: "#595966"
    outputSplit: "#595966"
    stripLine: "#737384"
    buttonLine: "#717187"
    shadow: "#80000000"
    scrollBar: "#8a8aa0"
    crosshair: "#18ffffff"

    ink: "#ffffff"
    dim: "#dcdce6"
    faint: "#b0b0c0"
    selectedFaint: "#f2f2f8"
    accentInk: "#000000"
    error: "#ff8b78"
    warning: "#fff97a"

    mute: "#ff9b6e"
    muteInk: "#2b0e00"
    solo: "#ff7ae0"
    soloInk: "#2b0024"
    monitorInk: "#000000"
    chosen: "#717187"
    chosenInk: "#ffffff"
    switchOn: "#a0a0b4"
    switchKnob: "#ffffff"
    ready: "#2dd303"
    selectedTint: 0.3
    selectedHotTint: 0.3
    selectedLine: 1

    capTop: "#c9c9d8"
    capAbove: "#5c5c6c"
    capBelow: "#6a6a7c"
    capBottom: "#9292a6"
    capLine: "#15151a"
    capHover: "#ffffff"
    capMark: "#1a1e20"
    ticks: "#5d5e6b"
    grooveTint: 0.75
    grooveWidth: 4
    levelGround: "#000000"
    levelInk: "#54ff54"

    stripRadius: 2
    buttonRadius: 4
    capRadius: 1
    hues: ["#6db1ff", "#c49aff", "#ff8f68", "#32c2a2", "#f08fbd", "#8cbc3d", "#dba355",
        "#91b2ca", "#b4a7d6", "#60bad0", "#da9e9e", "#8eb88f", "#adadad"]

    meter: MeterColors {
        well: "#000000"
        unlit: "#1b1d1b"
        low: "#04a600"
        mid: "#71c709"
        high: "#f8ea13"
        top: "#fd0d0e"
        bands: false
        line: "#ffff5c"
        over: "#ff0000"
    }

    matrix: MatrixColors {
        empty: "#000000"
        weak: "#000000"
        weakest: 0.7
        ink: "#000000"
        silencedInk: "#ffffff"
        hatch: "#77000000"
        shade: "#38000000"
    }
}
