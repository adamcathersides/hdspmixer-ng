// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// The output pair that a strip shows, while each has its own. Lit if that is the
// selected output.
T.AbstractButton {
    id: root

    property int pair
    property string title // of the strip
    property color accent: Theme.ink
    readonly property bool lit: pair === Mixer.selectedPair
    readonly property string output: Mixer.pairNames[pair] ?? ""

    implicitHeight: 17
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    text: output
    onPressed: Tips.hide(root)
    onHoveredChanged: hovered ? Tips.show(root, qsTr("Output: %1. Click to select another.").arg(output)) : Tips.hide(root)
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    Accessible.role: Accessible.ButtonMenu
    Accessible.name: qsTr("Output of %1: %2").arg(title).arg(output)

    background: Rectangle {
        radius: Theme.badgeRadius
        color: root.lit ? Qt.tint(Theme.raised, Qt.alpha(root.accent, 0.35)) : root.hovered ? Theme.hovered : Theme.raised
        border.width: 1
        border.color: Qt.alpha(root.accent, root.lit ? 1 : 0.5)
        FocusRing {
            accent: root.accent
            visible: root.visualFocus
        }
    }
    contentItem: Label {
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 9
        font.pixelSize: Theme.noteFontSize
        font.weight: Theme.strongWeight
        text: root.text
    }
}
