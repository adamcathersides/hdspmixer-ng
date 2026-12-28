// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The card's own settings and its clock, as hdspconf has them. The card says what it has.
SidePage {
    id: root

    readonly property CardModel card: Mixer.card
    function has(name: string): bool {
        return card.choices[name] !== undefined;
    }
    function value(name: string): int {
        return card.values[name] ?? -1;
    }
    // The item that is chosen, by the driver's name
    function chosenItem(name: string): string {
        return card.choices[name]?.[value(name)] ?? "";
    }

    title: qsTr("Card")
    closeName: "closeCard"
    first: source.visible ? source.current : null
    onOpenChanged: asked = null

    // --- What has to be confirmed

    property var asked: null // name and value, until it is answered
    function ask(name: string, value: int) {
        if (value !== root.value(name))
            asked = { name: name, value: value };
    }
    function answer(yes: bool) {
        const { name, value } = asked;
        asked = null;
        if (yes)
            card.set(name, value);
    }

    // --- Parts

    component Choice: ChoiceGrid {
        id: choice
        property string control // ALSA's name
        property bool asks: false
        property bool louderFirst: false // then only a louder one is asked about
        property string question
        objectName: control
        name: control
        width: parent?.width ?? 0
        visible: root.has(control)
        accent: root.accent
        options: (root.card.choices[control] ?? []).map(item => CardTexts.item(item))
        value: root.value(control)
        onChosen: value => {
            root.asked = null;
            if (asks && (!louderFirst || value < choice.value))
                root.ask(control, value);
            else if (value !== choice.value)
                root.card.set(control, value);
        }
        // Not before there is room for the question.
        onHeightChanged: if (questionLoader.active) root.reveal(choice)
        Loader {
            id: questionLoader
            width: parent.width
            active: root.asked?.name === choice.control
            visible: active
            sourceComponent: Question { text: choice.question }
        }
    }

    component Question: Column {
        property alias text: words.text
        topPadding: 4
        bottomPadding: 4
        spacing: 6
        Label {
            id: words
            objectName: "cardQuestion"
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.warning
        }
        Row {
            spacing: 6
            PageAction {
                objectName: "cardQuestionYes"
                accent: root.accent
                text: qsTr("Change")
                onActivated: root.answer(true)
            }
            PageAction {
                objectName: "cardQuestionNo"
                accent: root.accent
                text: qsTr("Cancel")
                onActivated: root.answer(false)
            }
        }
    }

    component Switch: SettingSwitch {
        property string control
        objectName: control
        visible: root.has(control)
        accent: root.accent
        on: root.value(control) === 1
        onActivated: root.card.set(control, on ? 0 : 1)
    }

    component Line: Item {
        id: line
        property string title
        property string text
        property color light: "transparent"
        width: parent?.width ?? 0
        height: 22
        Label {
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.dim
            text: line.title
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Light {
                anchors.verticalCenter: parent.verticalCenter
                visible: line.light.a > 0
                color: line.light
            }
            Label { text: line.text }
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: title + ": " + text
    }

    component State: Line { // of an input that can be the clock
        property string control
        readonly property string item: root.chosenItem(control)
        objectName: control
        visible: root.has(control)
        text: CardTexts.item(item)
        light: item === "Sync" ? Theme.ready : item === "Lock" ? Theme.warning : Theme.line
    }

    // --- The page

    Label {
        objectName: "noCardSettings"
        width: parent?.width ?? 0
        visible: !root.card.known
        wrapMode: Text.Wrap
        text: qsTr("The settings of this card are not supported yet. Use alsamixer to change them.")
    }
    Label {
        objectName: "cardProblem"
        width: parent?.width ?? 0
        visible: root.card.problem !== ""
        wrapMode: Text.Wrap
        color: Theme.warning
        text: root.card.problem
    }

    PagePart {
        title: qsTr("Clock")
        visible: root.card.known

        Choice {
            id: source
            control: "Sample Clock Source"
            title: qsTr("Source")
            asks: true
            question: qsTr("Changing the clock interrupts audio. Programs that are recording or playing may stop.")
        }
        Choice {
            control: "Preferred Sync Reference"
            title: qsTr("Preferred external source")
            asks: root.card.external
            question: qsTr("The card is using an external clock. Changing the source can interrupt audio.")
        }
        Column {
            width: parent.width
            Line {
                objectName: "rate"
                title: qsTr("Sample rate")
                text: root.card.rate > 0 ? CardTexts.kHz(root.card.rate) : qsTr("Unknown")
            }
            Line {
                objectName: "mode"
                title: qsTr("In use")
                text: !root.card.external ? qsTr("Internal clock")
                    : root.card.synced ? CardTexts.item(root.card.reference) : qsTr("External, not in sync")
                light: root.card.synced ? "transparent" : Theme.warning
            }
        }
    }

    PagePart {
        title: qsTr("Sync check")
        visible: root.card.known

        Column {
            width: parent.width
            State { control: "ADAT Lock Status"; title: qsTr("ADAT") }
            State { control: "ADAT Lock Status 1"; title: qsTr("ADAT1") }
            State { control: "ADAT Lock Status 2"; title: qsTr("ADAT2") }
            State { control: "ADAT Lock Status 3"; title: qsTr("ADAT3") }
            State { control: "SPDIF Lock Status"; title: qsTr("SPDIF") }
            State { control: "Word Clock Lock Status"; title: qsTr("Word clock") }
            State { control: "ADAT Sync Lock Status"; title: qsTr("ADAT sync") }
            Line {
                objectName: "externalRate"
                visible: root.has("External Rate")
                title: qsTr("External sample rate")
                text: CardTexts.listed(root.chosenItem("External Rate"))
            }
        }
    }

    PagePart {
        title: qsTr("SPDIF")
        visible: root.card.known

        Choice {
            control: "IEC958 Input Connector"
            title: qsTr("Input")
            columns: options.length > 3 ? 2 : 3
        }
        Line {
            objectName: "spdifRate"
            visible: root.has("SPDIF Sample Rate")
            title: qsTr("Input sample rate")
            text: CardTexts.listed(root.chosenItem("SPDIF Sample Rate"))
        }
        Column {
            width: parent.width
            Switch {
                control: "IEC958 Output also on ADAT1"
                text: qsTr("Output also on ADAT1")
                tip: qsTr("The optical output of ADAT1 carries SPDIF")
            }
            Switch {
                control: "IEC958 Professional Bit"
                text: qsTr("Professional")
                tip: qsTr("Channel status of the output: professional instead of consumer")
            }
            Switch {
                control: "IEC958 Emphasis Bit"
                text: qsTr("Emphasis")
                tip: qsTr("Channel status of the output: the signal has emphasis")
            }
            Switch {
                control: "IEC958 Non-audio Bit"
                text: qsTr("Non-audio")
                tip: qsTr("Channel status of the output: data such as AC-3, not PCM audio")
            }
        }
    }

    PagePart {
        id: analog
        title: qsTr("Analog")
        visible: ["Analog Extension Board", "XLR Breakout Cable", "AD Gain", "DA Gain", "Phones Gain"].some(name => root.has(name))
        readonly property string louder: qsTr("This setting is louder. Turn the monitors and headphones down first.")

        Choice {
            control: "AD Gain"
            title: qsTr("Input level")
        }
        Choice {
            control: "DA Gain"
            title: qsTr("Output level")
            asks: true
            louderFirst: true
            question: analog.louder
        }
        Choice {
            control: "Phones Gain"
            title: qsTr("Headphones level")
            asks: true
            louderFirst: true
            question: analog.louder
        }
        Column {
            width: parent.width
            Switch {
                control: "XLR Breakout Cable"
                text: qsTr("XLR breakout cable")
            }
            Switch {
                control: "Analog Extension Board"
                text: qsTr("Analog extension board")
                tip: qsTr("ADAT1 uses the internal connector")
            }
        }
    }

    PagePart {
        title: qsTr("At startup")
        visible: root.card.known

        Label {
            objectName: "keptText"
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.dim
            text: root.card.kept ? qsTr("The settings changed here are restored when the mixer service starts.")
                                 : qsTr("Nothing has been changed here. The card keeps its present settings until it is restarted.")
        }
        PageAction {
            objectName: "forgetCard"
            accent: root.accent
            enabled: root.card.kept
            text: qsTr("Do not restore")
            tip: qsTr("The present settings of the card stay as they are")
            onActivated: root.card.forget()
        }
    }
}
