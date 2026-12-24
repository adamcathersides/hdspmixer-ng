// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// A channel's name. Double-click or Enter to change it.
EditableText {
    id: root

    property string originalName
    property color plate: Theme.plate?.ground ?? "transparent"

    // The size at which it fits, within limits. The two of a pair use the smaller
    // one, so that they look alike.
    readonly property int fittingSize: normal.fits ? normal.size : smaller.fits || Theme.plate ? smaller.size : smaller.size - 1

    // Measured, as text does not shrink evenly.
    component Fit: TextMetrics {
        required property int size
        readonly property bool fits: Math.ceil(advanceWidth) <= root.width
        font.family: Theme.fontFamily
        font.pixelSize: size
        font.weight: Theme.strongWeight
        font.features: Theme.fontFeatures
        text: root.text
    }
    readonly property Fit normal: Fit { size: Theme.controlFontSize }
    readonly property Fit smaller: Fit { size: Theme.controlFontSize - 1 }

    // On a plate, a long name is narrowed, as far as one can still read it well.
    squeeze: Theme.plate ? Math.max(0.75, Math.min(1, (width - 2) / Math.ceil((textSize < normal.size ? smaller : normal).advanceWidth))) : 1
    color: Theme.plate?.ink ?? Theme.ink
    background: Rectangle {
        color: root.plate
        visible: color.a > 0
    }
    bold: true
    tip: text === originalName ? text : text + "\n" + originalName
    Accessible.role: Accessible.EditableText
    Accessible.name: qsTr("Name of %1").arg(originalName)
    Accessible.description: text
    onDoubleClicked: edit()
}
