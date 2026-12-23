// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A channel's name. Double-click or Enter to change it.
EditableText {
    id: root

    property string originalName

    bold: true
    tip: text === originalName ? text : text + "\n" + originalName
    Accessible.role: Accessible.EditableText
    Accessible.name: qsTr("Name of %1").arg(originalName)
    Accessible.description: text
    onDoubleClicked: edit()
}
