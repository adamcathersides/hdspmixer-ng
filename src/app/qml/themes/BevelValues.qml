// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Raised edges: an outline, and inside it a light line above and at the left, a dark
// one below and at the right.
QtObject {
    // Buttons. Their outline is ThemeValues.buttonLine.
    required property color light
    required property color shade
    // Boxes around what belongs together
    required property color boxLine
    required property color boxLight
    required property color boxShade
    required property color tickGround

    // A button's colour goes on down to a slightly darker one.
    function below(face: color): color {
        return Qt.darker(face, 1.08);
    }
    // The edges of a button that is lit take its hue.
    function litLine(face: color): color {
        return Qt.hsva(face.hsvHue, Math.min(1, face.hsvSaturation * 1.33), 0.56, 1);
    }
    function litLight(face: color): color {
        return Qt.hsva(face.hsvHue, Math.min(1, face.hsvSaturation * 1.44), 0.9, 1);
    }
    function litShade(face: color): color {
        return Qt.hsva(face.hsvHue, Math.min(1, face.hsvSaturation * 1.2), 0.86, 1);
    }
}
