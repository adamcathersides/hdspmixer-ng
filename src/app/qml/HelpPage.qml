// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The help: which version this is, where to read more, and the keys. There is no need
// for a card or the service.
SidePage {
    id: root

    readonly property string site: "https://adamcathersides.github.io/hdspmixer-ng/"
    readonly property string project: "https://github.com/adamcathersides/hdspmixer-ng"
    property string unopened // an address that no browser was found for
    // Whether something has opened it
    property var openAddress: address => Qt.openUrlExternally(address)

    title: qsTr("Help")
    closeName: "closeHelp"
    first: documentation
    onOpenChanged: if (open) unopened = ""

    // Nothing down there takes the focus.
    Keys.onUpPressed: scrollBy(-40)
    Keys.onDownPressed: scrollBy(40)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            scrollBy(event.key === Qt.Key_PageUp ? -300 : 300);
            event.accepted = true;
        }
    }

    component Words: Label {
        width: parent?.width ?? 0
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }
    component Link: PageAction {
        required property string address
        accent: root.accent
        tip: address
        Accessible.role: Accessible.Link
        Accessible.name: text
        onActivated: root.unopened = root.openAddress(address) ? "" : address
    }

    PagePart {
        title: "HDSPMixer-NG"

        Words {
            objectName: "version"
            text: qsTr("Version %1").arg(Application.version)
            visible: Application.version !== ""
        }
        Words {
            color: Theme.dim
            text: qsTr("A mixer for RME HDSP and HDSPe sound cards. It is free software under the GPL, version 2 or later, and not affiliated with RME.")
        }
        Flow {
            width: parent.width
            spacing: 6
            Link {
                id: documentation
                objectName: "documentation"
                text: qsTr("Documentation")
                address: root.site
            }
            Link {
                objectName: "releases"
                text: qsTr("Releases")
                address: root.project + "/releases"
            }
            Link {
                objectName: "report"
                text: qsTr("Report a problem")
                address: root.project + "/issues"
            }
        }
        Words {
            objectName: "unopened"
            visible: root.unopened !== ""
            color: Theme.warning
            text: qsTr("No browser could be opened. The address is %1").arg(root.unopened)
        }
    }

    PagePart {
        title: qsTr("First steps")

        Repeater {
            model: [
                qsTr("Click an output to see and change the mix that it plays."),
                qsTr("Drag a fader from anywhere on it. Hold Shift for fine moves."),
                Look.faderDoubleClick ? qsTr("Double-click a fader for 0 dB, or a name to rename it.")
                                      : qsTr("Press Home on a fader for 0 dB. Double-click a name to rename it."),
                qsTr("Right-click a strip for more, such as groups and what an output is used as."),
                qsTr("Right-click a control and choose Learn MIDI to use a knob or button for it."),
                qsTr("The mix stays when this window is closed.")
            ]
            Words {
                required property string modelData
                text: modelData
            }
        }
    }

    PagePart {
        title: qsTr("Keys")

        Repeater {
            model: [
                { keys: "X", does: qsTr("Switch between mixer and matrix") },
                { keys: "M", does: qsTr("Mixer") },
                { keys: "1, 2, 3", does: qsTr("Fold a row of the mixer") },
                { keys: "C", does: qsTr("Fold the control room") },
                { keys: "D, O, B", does: qsTr("Dim, mono, Speaker B") },
                { keys: qsTr("Hold T"), does: qsTr("Talk") },
                { keys: "Ctrl+1 \u2026 8", does: qsTr("Recall a snapshot") },
                { keys: "Ctrl+Z", does: qsTr("Undo") },
                { keys: "Ctrl+Shift+Z", does: qsTr("Redo") },
                { keys: "Ctrl+,", does: qsTr("Settings") },
                { keys: "F1", does: qsTr("This help") },
                { keys: "Esc", does: qsTr("Close the settings or the help") }
            ]
            Item {
                id: line
                required property var modelData
                width: parent?.width ?? 0
                height: does.height
                Label {
                    width: 96
                    font.weight: Font.DemiBold
                    text: line.modelData.keys
                }
                Label {
                    id: does
                    x: 104
                    width: parent.width - x
                    wrapMode: Text.Wrap
                    color: Theme.dim
                    text: line.modelData.does
                }
            }
        }
    }
}
