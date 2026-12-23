// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// After the original hdspmixer: slate boxes and buttons with raised edges, black
// displays with green digits, small ribbed caps beside a scale, names on plates, and
// lights in green, yellow and red.
ThemeValues {
    name: "classic"
    title: qsTr("Classic")

    ground: "#595966"
    well: "#000000"
    strip: "#2e3038"
    raised: "#4f4f5d"
    hovered: "#616176"
    line: "#7a7a8f"
    popup: "#474752"
    popupHover: "#616176"
    popupLine: "#27272b"
    outputsGround: "#595966"
    outputStrip: "#2e3038"
    panel: "#595966"
    page: "#595966"
    statusBar: "#474752"
    badge: "#737384"
    badgeInk: "#000000"
    split: "#595966"
    outputSplit: "#595966"
    stripLine: "transparent"
    buttonLine: "#27272b"
    shadow: "transparent"
    scrollBar: "#8a8aa0"
    crosshair: "#18ffffff"

    ink: "#ffffff"
    dim: "#ececf0"
    faint: "#b0b0c0"
    selectedFaint: "#b0b0c0"
    accentInk: "#000000"
    panelInk: "#ffffff"
    error: "#ffa898"
    warning: "#fffb7e"

    mute: "#ff9e7f"
    muteInk: "#100907"
    solo: "#ff7fdd"
    soloInk: "#100907"
    muteIdle: "#fffb7e"
    muteIdleInk: "#100907"
    soloIdle: "#ff7f7f"
    soloIdleInk: "#100907"
    monitorOn: "#fffb7e"
    monitorInk: "#100907"
    groupOn: "#7fff7f"
    groupInk: "#071007"
    chosen: "#7fff7f"
    chosenInk: "#071007"
    switchOn: "#a0a0b4"
    switchKnob: "#ffffff"
    ready: "#2dd303"
    selectedTint: 0
    selectedHotTint: 0
    selectedLine: 2
    selectedOutset: 2

    capTop: "#c9c9d8"
    capAbove: "#5c5c6c"
    capBelow: "#6a6a7c"
    capBottom: "#9292a6"
    capLine: "#15151a"
    capHover: "#ffffff"
    capMark: "#1a1e20"
    ticks: "#555762"
    grooveTint: 0
    grooveWidth: 2
    groove: "#27272b"
    grooveEdge: "#6a6a80"
    panMark: "#7df846"
    levelGround: "#000000"
    levelInk: "#00ff00"
    levelOff: "#00a800"

    stripRadius: 0
    buttonRadius: 3
    capRadius: 0
    square: true
    meterWidth: 17
    meterGap: 4
    peakBoxes: true
    bevel: BevelValues {
        light: "#6a6a80"
        shade: "#3f3f49"
        boxLine: "#3d3d42"
        boxLight: "#717187"
        boxShade: "#53535e"
        tickGround: "#1a1e20"
    }
    plate: PlateValues {
        ground: "#7d7d90"
        hot: "#a0a0b4"
        ink: "#000000"
    }
    cap: CapValues {
        width: 23
        light: "#565668"
        shade: "#3a3a48"
        innerLight: "#40ffffff"
        innerShade: "#38000000"
        marksLeft: 13
        marksWidth: 17
        face: Gradient {
            GradientStop { position: 0; color: "#b4b4c4" }
            GradientStop { position: 2 / 18; color: "#b4b4c4" }
            GradientStop { position: 2.001 / 18; color: "#a3a3b3" }
            GradientStop { position: 4 / 18; color: "#a3a3b3" }
            GradientStop { position: 4.001 / 18; color: "#9a9aaa" }
            GradientStop { position: 6 / 18; color: "#9a9aaa" }
            GradientStop { position: 6.001 / 18; color: "#8c8c9c" }
            GradientStop { position: 7 / 18; color: "#8c8c9c" }
            GradientStop { position: 7.001 / 18; color: "#767686" }
            GradientStop { position: 8 / 18; color: "#767686" }
            GradientStop { position: 8.001 / 18; color: "#50505f" }
            GradientStop { position: 9 / 18; color: "#50505f" }
            GradientStop { position: 9.001 / 18; color: "#c6c6d6" }
            GradientStop { position: 10 / 18; color: "#c6c6d6" }
            GradientStop { position: 10.001 / 18; color: "#b0b0c0" }
            GradientStop { position: 12 / 18; color: "#b0b0c0" }
            GradientStop { position: 12.001 / 18; color: "#a0a0b0" }
            GradientStop { position: 14 / 18; color: "#a0a0b0" }
            GradientStop { position: 14.001 / 18; color: "#8b8b9b" }
            GradientStop { position: 16 / 18; color: "#8b8b9b" }
            GradientStop { position: 16.001 / 18; color: "#7b7b8b" }
            GradientStop { position: 17 / 18; color: "#7b7b8b" }
            GradientStop { position: 17.001 / 18; color: "#4c4c5c" }
            GradientStop { position: 1; color: "#4c4c5c" }
        }
    }

    font: "LiberationSans-Regular"
    strongFont: "LiberationSans-Bold"
    strongWeight: Font.Normal
    controlFontSize: 12
    hues: ["#6db1ff", "#c49aff", "#ff8f68", "#32c2a2", "#f08fbd", "#8cbc3d", "#dba355",
        "#91b2ca", "#b4a7d6", "#60bad0", "#da9e9e", "#8eb88f", "#adadad"]

    meter: MeterColors {
        well: "#000000"
        unlit: "#000000"
        low: "#01a500"
        mid: "#71c709"
        high: "#f8eb13"
        top: "#fd0e0e"
        bands: false
        line: "#ffff45"
        frame: 2
        shaded: 0.26
        ramp: ["#01a500", "#1caf03", "#4cbc06", "#71c709", "#a6d70d", "#dbe711",
            "#f8eb13", "#f9bb12", "#fb7c11", "#fc330e", "#fd0e0e"]
        rampAt: [0, 0.12, 0.32, 0.48, 0.625, 0.75, 0.825, 0.87, 0.92, 0.97, 1]
        lineRows: ["#ebe000", "#ffff45", "#ffffab", "#ffff45", "#ebe000"]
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
