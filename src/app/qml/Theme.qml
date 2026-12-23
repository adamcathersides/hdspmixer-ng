// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick

QtObject {
    readonly property color ground: "#202327"
    readonly property color well: "#15171a"
    readonly property color strip: "#2a2e33"
    readonly property color raised: "#31363c"
    readonly property color line: "#3b4148"
    readonly property color popup: "#3a4047"
    readonly property color outputsGround: "#1a1c20"
    readonly property color outputStrip: "#24272b"

    readonly property color ink: "#eceae4"
    readonly property color dim: "#9aa1a9"
    readonly property color faint: "#79818a"

    readonly property color mute: "#ef5b45"
    readonly property color muteInk: "#1b0906"
    readonly property color solo: "#f5c84c"
    readonly property color soloInk: "#231a00"

    // One for each output pair, over and over.
    readonly property list<color> hues: ["#7ab8ff", "#c9a2ff", "#ff9f7d", "#5fd6bb", "#f29bc4",
        "#a9cf6a", "#e3b77a", "#8fb0c9", "#b4a7d6", "#7fc7d9", "#d99b9b", "#9fc3a0", "#b8b8b8"]
    function hue(pair: int): color {
        return hues[Math.max(0, pair) % hues.length];
    }

    readonly property int transition: 120 // ms, for changes of state only
    readonly property int minStripWidth: 56
    readonly property int maxStripWidth: 160
    readonly property int pairGap: 6
    readonly property int labelWidth: 30 // of a row's header

    readonly property string fontFamily: medium.font.family
    readonly property int fontSize: 13
    // Digits of equal width, so that numbers do not jitter.
    readonly property var fontFeatures: ({ "tnum": 1 })
    readonly property FontLoader medium: FontLoader { source: Qt.resolvedUrl("fonts/Medium.ttf") }
    readonly property FontLoader semiBold: FontLoader { source: Qt.resolvedUrl("fonts/SemiBold.ttf") }
}
