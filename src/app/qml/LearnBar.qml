// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Says what to do while a knob or button is being learned, what came of it, and where a
// knob has to go that has no effect yet. It lies over the status bar, so that nothing
// moves when it comes and goes, and takes no focus.
FocusScope {
    id: root

    property color accent: Theme.ink
    property Item view: null // what has the focus afterwards, if this had it
    readonly property bool learning: Mixer.midi.learnState === "learning"
    readonly property list<string> also: Mixer.midi.learnedAlso
    readonly property string result: {
        switch (Mixer.midi.learnState) {
        case "learned": return Mixer.midi.learnedSource === "" ? "" : learnedText();
        case "timedOut": return qsTr("No MIDI input received. %1 was not assigned.").arg(Mixer.midi.learnTarget);
        case "busy": return qsTr("MIDI Learn is active in another window. Retry when it has finished.");
        }
        return "";
    }
    readonly property string request: {
        if (Mixer.midi.learnOneWay)
            return qsTr("Turn the control in the opposite direction.");
        const shape = Mixer.midi.learnShape;
        const what = shape === "level" || shape === "pan" ? qsTr("Turn a knob in both directions, or move a fader, to assign %1.")
            : shape === "hold" ? qsTr("Press and release a button to assign %1.") : qsTr("Press a button to assign %1.");
        return what.arg(Mixer.midi.learnTarget) + (Mixer.midi.anyPresent ? "" : " " + qsTr("No MIDI device is connected."));
    }
    readonly property string waiting: {
        const path = Mixer.midi.waitingPath, shape = Mixer.midi.waitingShape;
        return path === "" ? "" : qsTr("Controller position for %1: %2.").arg(Mixer.midi.waitingTarget).arg(place(path, shape, Mixer.midi.waitingPosition))
            + " " + goal(path, shape, Mixer.midi.waitingFor);
    }
    readonly property string message: learning ? request : result !== "" ? result : waiting

    function learnedText(): string {
        const said = [qsTr("%1 of %2 is assigned to %3.").arg(Mixer.midi.learnedSource).arg(Mixer.midi.learnedDevice).arg(Mixer.midi.learnTarget)];
        if (Mixer.midi.learnedWaits)
            said.push(goal(Mixer.midi.learnPath, Mixer.midi.learnShape, Mixer.midi.learnPosition));
        if (also.length > 2)
            said.push(qsTr("Also assigned to %1 other controls.").arg(also.length));
        else if (also.length === 2)
            said.push(qsTr("Also assigned to %1 and %2.").arg(also[0]).arg(also[1]));
        else if (also.length === 1)
            said.push(qsTr("Also assigned to %1.").arg(also[0]));
        return said.join(" ");
    }
    // A position in words
    function place(path: string, shape: string, position: real): string {
        if (shape === "pan") {
            const amount = Math.round((position - 0.5) * 200);
            return amount === 0 ? qsTr("the centre") : amount < 0 ? qsTr("%1% left").arg(-amount) : qsTr("%1% right").arg(amount);
        }
        const level = Levels.fromPosition(position, /^\/(input|playback)\//.test(path) ? 2 : 1);
        return level > 0 ? qsTr("%1 dB").arg(Levels.text(level)) : qsTr("off");
    }
    function goal(path: string, shape: string, position: real): string {
        return shape === "level" && position <= 0 ? qsTr("Move to minimum to pick up.")
                                                  : qsTr("Move to %1 to pick up.").arg(place(path, shape, position));
    }

    visible: message !== ""
    onVisibleChanged: if (!visible && focus) view?.forceActiveFocus(Qt.OtherFocusReason)
    implicitHeight: Math.max(30, Math.ceil(words.implicitHeight) + 12)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text

    // Wherever the focus is, and for nothing else
    Shortcut {
        sequence: "Escape"
        autoRepeat: false
        enabled: root.learning
        onActivated: Mixer.cancelLearn()
    }
    Keys.onEscapePressed: event => { if (!event.isAutoRepeat) Mixer.midi.dismiss(); }
    // Longer for somebody who is about to press the button
    Timer {
        objectName: "learnTimer"
        interval: 6000
        running: root.result !== "" && !hover.hovered && !root.activeFocus
        onTriggered: Mixer.midi.dismiss()
    }

    component Action: ToggleButton {
        implicitHeight: 22
        on: !Theme.bevel
        accent: root.accent
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.checkable: false
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bevel ? Theme.statusBar : Theme.strip
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    HoverHandler { id: hover }
    // Nothing gets through to what is below.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: {}
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 7

        Light {
            size: Theme.bevel ? 11 : 8
            color: root.accent
            visible: root.learning
        }
        Label {
            id: words
            objectName: "learnText"
            Layout.fillWidth: true
            Layout.maximumWidth: Math.ceil(implicitWidth)
            Layout.rightMargin: 14
            wrapMode: Text.Wrap
            text: root.message
        }
        Action {
            objectName: "learnCancel"
            visible: root.learning
            text: qsTr("Cancel")
            onActivated: Mixer.cancelLearn()
        }
        Action {
            objectName: "learnOnly"
            visible: !root.learning && root.result !== "" && root.also.length > 0
            text: qsTr("Remove other assignments")
            tip: qsTr("Keep only the new assignment for this controller")
            onActivated: Mixer.keepOnlyMapping(Mixer.midi.learnedId)
        }
        Item { Layout.fillWidth: true }
    }
}
