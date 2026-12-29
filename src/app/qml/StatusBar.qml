// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

// The line at the bottom: the card, and what is wrong or else what one can do.
Rectangle {
    id: root

    property bool ready: false
    property list<string> hints
    property string notice // less than a warning, more than a hint
    property string readout // of the matrix

    property bool compact: false // room for one thing only
    signal cardRequested // its name was clicked
    readonly property int roomiest: hint.urgent ? 48 : 30 // whatever the width
    implicitHeight: Math.max(30, Math.ceil(hint.implicitHeight) + 12)
    color: Theme.statusBar

    Ridge { width: parent.width }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 20

        Row {
            id: cardRow
            visible: !root.compact || !hint.urgent
            readonly property string tip: qsTr("Clock, SPDIF and levels of the card (K)")
            TapHandler { onTapped: if (root.ready) root.cardRequested() }
            HoverHandler { onHoveredChanged: hovered && root.ready ? Tips.show(cardRow, cardRow.tip) : Tips.hide(cardRow) }
            spacing: 7
            Light {
                anchors.verticalCenter: parent.verticalCenter
                size: Theme.bevel ? 11 : 8
                color: root.ready ? (Mixer.card.synced ? Theme.ready : Theme.warning) : Mixer.connected || Launcher.starting ? Theme.warning : Theme.error
            }
            Label {
                objectName: "status"
                font.pixelSize: Theme.controlFontSize
                font.weight: Theme.bevel ? Font.DemiBold : Font.Medium
                readonly property CardModel card: Mixer.card
                readonly property string clock: card.rate <= 0 ? "" : CardTexts.kHz(card.rate) + ", "
                    + (!card.external ? qsTr("internal clock") : !card.synced ? qsTr("no external clock") : qsTr("clock: %1").arg(CardTexts.item(card.reference)))
                readonly property string rate: clock !== "" ? clock : ({
                    "single": qsTr("32\u201348 kHz"), "double": qsTr("64\u201396 kHz"), "quad": qsTr("128\u2013192 kHz")
                })[Mixer.sampleSpeed] ?? ""
                text: !Mixer.connected ? (Launcher.starting ? qsTr("Starting") : qsTr("Not connected"))
                    : !Mixer.cardPresent ? qsTr("No card")
                    : root.compact && rate !== "" ? rate : rate === "" ? Mixer.cardName : Mixer.cardName + ", " + rate
            }
        }

        Label {
            id: hint
            objectName: "hint"
            readonly property bool warns: Mixer.warnings.length > 0 && root.ready
            readonly property bool unsynced: root.ready && !Mixer.card.synced
            readonly property bool urgent: Mixer.lastError !== "" || warns || unsynced || root.ready && root.notice !== ""
            Layout.fillWidth: true
            font.pixelSize: Theme.controlFontSize
            wrapMode: urgent ? Text.Wrap : Text.NoWrap
            maximumLineCount: urgent ? 2 : 1
            elide: Text.ElideRight
            color: Mixer.lastError !== "" ? Theme.error : warns || unsynced ? Theme.warning : Theme.dim
            // Without a mixer, the message in the middle of the window says the rest.
            text: Mixer.lastError !== "" ? Mixer.lastError
                : warns ? Mixer.warnings.join("   ")
                : !root.ready ? qsTr("F1: help")
                : unsynced ? qsTr("The external clock is not in sync. See Card.")
                : root.notice !== "" ? root.notice : root.hints.join("      ")

            HoverHandler {
                onHoveredChanged: hovered && hint.urgent ? Tips.show(hint, hint.text) : Tips.hide(hint)
            }
        }
        Label {
            objectName: "readout"
            Layout.maximumWidth: root.width * 0.4
            visible: root.readout !== "" && root.ready
            elide: Text.ElideMiddle
            font.pixelSize: Theme.controlFontSize
            font.weight: Font.DemiBold
            text: root.readout
        }
    }
}
