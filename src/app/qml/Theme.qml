// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick

QtObject {
    // In the order in which one chooses among them
    readonly property list<ThemeValues> all: [
        DarkTheme {}, LightTheme {}, ContrastTheme {},
        ClassicTheme {}, SolarizedDarkTheme {}, SolarizedLightTheme {}
    ]
    readonly property ThemeValues wanted: {
        for (const theme of all)
            if (theme.name === Look.theme)
                return theme;
        return all[0];
    }
    // The chosen one. It changes while transition is 0, so that everything changes at
    // the same time.
    property ThemeValues now: all[0]
    property bool changing: false
    function change() {
        changing = true;
        now = wanted;
        changing = false;
    }
    onWantedChanged: change()
    Component.onCompleted: change()

    // How much larger than its size everything is drawn: Main sets it. For what has to
    // know of the window's or the screen's pixels.
    property real zoom: 1

    readonly property color ground: now.ground
    readonly property color well: now.well
    readonly property color strip: now.strip
    readonly property color raised: now.raised
    readonly property color hovered: now.hovered
    readonly property color line: now.line
    readonly property color popup: now.popup
    readonly property color popupHover: now.popupHover
    readonly property color popupLine: now.popupLine
    readonly property color outputsGround: now.outputsGround
    readonly property color outputStrip: now.outputStrip
    readonly property color panel: now.outputsGround
    readonly property color page: now.page
    readonly property color statusBar: now.statusBar
    readonly property color badge: now.badge
    readonly property color badgeInk: now.badgeInk
    readonly property color split: now.split
    readonly property color outputSplit: now.outputSplit
    readonly property color stripLine: now.stripLine
    readonly property color buttonLine: now.buttonLine
    readonly property color shadow: now.shadow
    readonly property color scrollBar: now.scrollBar
    readonly property color crosshair: now.crosshair

    readonly property color ink: now.ink
    readonly property color dim: now.dim
    readonly property color faint: now.faint
    readonly property color selectedFaint: now.selectedFaint
    readonly property color accentInk: now.accentInk
    readonly property color panelInk: now.panelInk
    readonly property color error: now.error
    readonly property color warning: now.warning

    readonly property color mute: now.mute
    readonly property color muteInk: now.muteInk
    readonly property color solo: now.solo
    readonly property color soloInk: now.soloInk
    readonly property color muteIdle: now.muteIdle
    readonly property color muteIdleInk: now.muteIdleInk
    readonly property color soloIdle: now.soloIdle
    readonly property color soloIdleInk: now.soloIdleInk
    readonly property color chosen: now.chosen
    readonly property color chosenInk: now.chosenInk
    readonly property color switchOn: now.switchOn
    readonly property color switchKnob: now.switchKnob
    readonly property color ready: now.ready
    readonly property real selectedTint: now.selectedTint
    readonly property real selectedHotTint: now.selectedHotTint
    readonly property int selectedLine: now.selectedLine
    readonly property int selectedOutset: now.selectedOutset

    readonly property color capTop: now.capTop
    readonly property color capAbove: now.capAbove
    readonly property color capBelow: now.capBelow
    readonly property color capBottom: now.capBottom
    readonly property color capLine: now.capLine
    readonly property color capHover: now.capHover
    readonly property color capMark: now.capMark
    readonly property color ticks: now.ticks
    readonly property real grooveTint: now.grooveTint
    readonly property int grooveWidth: now.grooveWidth
    readonly property color groove: now.groove
    readonly property color grooveEdge: now.grooveEdge
    readonly property color panMark: now.panMark
    readonly property color levelGround: now.levelGround
    readonly property color levelInk: now.levelInk
    readonly property color levelOff: now.levelOff

    readonly property int stripRadius: now.stripRadius
    readonly property int buttonRadius: now.buttonRadius
    readonly property int capRadius: now.capRadius
    readonly property bool square: now.square
    readonly property int meterWidth: now.meterWidth
    readonly property int meterGap: now.meterGap
    readonly property BevelValues bevel: now.bevel
    readonly property PlateValues plate: now.plate
    readonly property CapValues cap: now.cap
    // The radius of a corner that is round in most themes
    function corner(radius: int): int {
        return now.square ? 0 : radius;
    }
    readonly property color monitorOn: now.monitorOn
    readonly property color monitorInk: now.monitorInk
    readonly property color talk: now.mute // an open microphone
    readonly property color talkInk: now.muteInk
    readonly property color groupOn: now.groupOn
    readonly property color groupInk: now.groupInk
    readonly property color groupMark: now.ink // around the strips of a group

    // One for each output pair, over and over.
    readonly property list<color> hues: now.hues
    function hue(pair: int): color {
        return hues[Math.max(0, pair) % hues.length];
    }

    readonly property MeterColors meter: now.meter
    readonly property MatrixColors matrix: now.matrix

    // What the web interface needs of it, by the names in mixer.css
    function webColors(): var {
        const colors = {};
        const css = color => {
            const text = String(color); // "#aarrggbb" if transparent
            return text.length === 9 ? "#" + text.slice(3) + text.slice(1, 3) : text;
        };
        for (const name of ["ground", "well", "strip", "raised", "hovered", "line", "outputsGround", "outputStrip",
                "stripLine", "buttonLine", "ink", "dim", "panelInk", "accentInk", "warning", "mute", "muteInk", "solo", "soloInk",
                "muteIdle", "muteIdleInk", "soloIdle", "soloIdleInk", "monitorOn", "monitorInk", "chosen", "chosenInk", "switchOn",
                "switchKnob", "popup", "popupHover", "popupLine", "page", "error", "ready", "groupOn", "groupInk", "capTop", "capAbove", "capBelow", "capBottom", "capLine", "ticks", "groove"])
            colors[name] = css(now[name]);
        for (const name of ["Unlit", "Low", "Mid", "High", "Top", "Line", "Over"])
            colors["meter" + name] = css(now.meter[name.toLowerCase()]);
        now.hues.forEach((hue, i) => { colors["hue" + i] = css(hue); });
        return colors;
    }

    readonly property int transition: changing ? 0 : 120 // ms, for changes of state only
    readonly property int minStripWidth: 56
    readonly property int maxStripWidth: 160
    readonly property int pairGap: 6
    readonly property int labelWidth: 30 // of a row's header
    readonly property int panelWidth: 220
    readonly property int panelFoldedWidth: 36
    readonly property int talkHeight: 46
    readonly property int badgeHeight: 14
    readonly property int outputRoom: 20 // for a strip's OutputButton
    readonly property int badgeRadius: corner(3)
    readonly property int popupRadius: bevel ? 4 : 7
    readonly property int popupItemRadius: bevel ? 2 : 4
    readonly property int focusRadius: bevel ? 3 : 5
    readonly property int snapshotHeight: 26
    readonly property int groupMarkRadius: corner(6)
    readonly property int panelGap: bevel ? 26 : 18 // between its sections

    readonly property string fontFamily: medium.font.family
    readonly property int fontSize: 13
    readonly property string font: now.font
    readonly property string strongFont: now.strongFont
    readonly property int strongWeight: now.strongWeight
    readonly property int controlFontSize: now.controlFontSize
    readonly property int badgeFontSize: 10
    readonly property int noteFontSize: 11
    readonly property int sectionFontSize: 12
    readonly property int largeFontSize: 15
    readonly property int arrowFontSize: 16
    // Digits of equal width, so that numbers do not jitter.
    readonly property var fontFeatures: ({ "tnum": 1 })
    readonly property FontLoader medium: FontLoader { source: Qt.resolvedUrl("fonts/" + Theme.font + ".ttf") }
    readonly property FontLoader semiBold: FontLoader { source: Qt.resolvedUrl("fonts/" + Theme.strongFont + ".ttf") }
    // For the arrow, which the other family lacks: Qt then looks among all that are loaded.
    readonly property FontLoader symbols: FontLoader { source: Qt.resolvedUrl("fonts/LiberationSans-Regular.ttf") }
}
