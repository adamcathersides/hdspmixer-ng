// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A raised area: an outline, a light line inside it above and at the left, a dark one
// below and at the right, and the face.
Item {
    id: root

    property color line
    property color light
    property color shade
    property color face
    property color below: face // the lower end of the face
    property int radius: 3

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.line
    }
    Rectangle {
        x: 1
        y: 1
        width: root.width - 2
        height: root.height - 2
        radius: root.radius - 1
        color: root.light
    }
    Rectangle {
        x: 2
        y: 2
        width: root.width - 3
        height: root.height - 3
        radius: root.radius - 1
        color: root.shade
    }
    Rectangle {
        x: 2
        y: 2
        width: root.width - 4
        height: root.height - 4
        radius: Math.max(0, root.radius - 2)
        gradient: Gradient {
            GradientStop { position: 0; color: root.face }
            GradientStop { position: 1; color: root.below }
        }
    }
}
