// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

// A line of text with buttons. It lies over the status bar, so that nothing moves when
// it comes and goes, and takes no focus.
FocusScope {
    id: root

    property color accent: Theme.ink
    property Item view: null // what has the focus afterwards, if this had it
    property string text
    property string textName // the objectName of the text
    property bool lit: false // a light before the text
    property alias spacing: row.spacing
    property alias actions: row.data // after the text; the last takes the room that is left

    function leave() {
        if (focus)
            view?.forceActiveFocus(Qt.OtherFocusReason);
    }

    implicitHeight: Math.max(30, Math.ceil(words.implicitHeight) + 12)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text

    Rectangle {
        anchors.fill: parent
        color: Theme.bevel ? Theme.statusBar : Theme.strip
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    // Nothing gets through to what is below.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: {}
    }

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16

        Light {
            size: Theme.bevel ? 11 : 8
            color: root.accent
            visible: root.lit
        }
        Label {
            id: words
            objectName: root.textName
            Layout.fillWidth: true
            Layout.maximumWidth: Math.ceil(implicitWidth)
            Layout.rightMargin: 14
            wrapMode: Text.Wrap
            text: root.text
        }
    }
}
