// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A theme in small, to choose it: two strips above two outputs, the first of them
// selected, in that theme's own colours.
T.AbstractButton {
    id: root

    required property ThemeValues theme
    property bool on: false
    property color accent: Theme.ink
    signal activated

    implicitHeight: picture.height + 5 + label.height
    focusPolicy: on || activeFocus ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
    onPressed: activated()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Accessible.role: Accessible.RadioButton
    Accessible.name: qsTr("Theme: %1").arg(theme.title)
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onPressAction: activated()
    Accessible.onToggleAction: activated()

    component Bar: Rectangle { // a part of the meter it is in
        property real sound
        property real from
        property real to
        y: Math.round((1 - Math.min(to, sound)) * parent.height)
        width: parent.width
        height: Math.max(0, Math.round((1 - from) * parent.height) - y)
    }
    component SmallStrip: Rectangle {
        id: strip
        property color hue
        property real level
        property real sound

        width: 38
        radius: Math.min(3, root.theme.stripRadius)
        border.color: root.theme.stripLine
        border.width: root.theme.stripLine.a > 0 ? 1 : 0

        Rectangle {
            x: 13
            y: 5
            width: 2
            height: parent.height - 10
            color: root.theme.line
        }
        Rectangle {
            x: 13
            y: cap.y
            width: 2
            height: parent.height - 5 - y
            color: strip.hue
            visible: root.theme.grooveTint > 0
        }
        Rectangle {
            id: cap
            x: root.theme.cap ? 10 : 7
            y: 5 + (1 - strip.level) * (parent.height - 10 - height)
            width: root.theme.cap ? 8 : 14
            height: 6
            radius: 1
            color: root.theme.capAbove
            border.color: root.theme.capLine
            border.width: root.theme.capLine.a > 0 ? 1 : 0
        }
        Rectangle {
            x: 27
            y: 5
            width: 5
            height: parent.height - 10
            color: root.theme.meter.well

            Bar { sound: strip.sound; to: 0.62; color: root.theme.meter.low }
            Bar { sound: strip.sound; from: 0.62; to: 0.82; color: root.theme.meter.mid }
            Bar { sound: strip.sound; from: 0.82; to: 1; color: root.theme.meter.high }
        }
    }

    contentItem: Item {
        Rectangle {
            id: picture
            width: parent.width
            height: 62
            radius: 5
            color: root.theme.ground
            border.color: root.on ? root.accent : Theme.line
            border.width: root.on ? 2 : 1

            Rectangle { // the outputs' ground
                x: parent.border.width
                y: 36
                width: parent.width - 2 * x
                height: 12
                color: root.theme.outputsGround
            }
            Rectangle { // and the lower part of it, which has round corners
                x: parent.border.width
                y: 40
                width: parent.width - 2 * x
                height: parent.height - y - parent.border.width
                radius: 4
                color: root.theme.outputsGround
            }
            Row {
                x: Math.round((parent.width - width) / 2)
                y: 5
                spacing: 3
                SmallStrip {
                    height: 28
                    color: root.theme.strip
                    hue: root.theme.hues[0]
                    level: 0.75
                    sound: 0.9
                }
                SmallStrip {
                    height: 28
                    color: root.theme.strip
                    hue: root.theme.hues[0]
                    level: 0.35
                    sound: 0.55
                }
            }
            Row {
                x: Math.round((parent.width - width) / 2)
                y: 39
                spacing: 3
                Repeater {
                    model: 2
                    Rectangle {
                        required property int index
                        width: 38
                        height: 18
                        radius: Math.min(3, root.theme.stripRadius)
                        color: index === 0 ? Qt.tint(root.theme.strip, Qt.alpha(root.theme.hues[0], root.theme.selectedTint))
                                           : root.theme.outputStrip
                        border.color: index === 0 && root.theme.selectedLine > 0 ? root.theme.hues[0] : root.theme.stripLine
                        border.width: border.color.a > 0 ? 1 : 0
                        Rectangle {
                            x: 4
                            y: 4
                            width: parent.width - 8
                            height: root.theme.plate ? 4 : 2
                            color: root.theme.plate && parent.index > 0 ? root.theme.plate.ground : root.theme.hues[parent.index]
                        }
                        Rectangle {
                            x: 10
                            y: 10
                            width: parent.width - 20
                            height: 2
                            color: root.theme.ink
                        }
                    }
                }
            }
            Rectangle {
                objectName: "check"
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
                width: 18
                height: 18
                radius: 9
                color: root.accent
                border.color: Theme.strip
                border.width: 2
                visible: root.on
                Label {
                    anchors.centerIn: parent
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: Theme.accentInk
                    text: "\u2713"
                }
            }
            FocusRing {
                anchors.margins: -3
                radius: 7
                accent: Theme.ink
                visible: root.visualFocus
            }
        }
        Label {
            id: label
            y: picture.height + 5
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.theme.title
            color: root.on || root.hovered ? Theme.ink : Theme.dim
        }
    }
}
