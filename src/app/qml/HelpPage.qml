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
            text: qsTr("A mixer for RME HDSP and HDSPe sound cards. Free software, licensed under the GPL, version 2 or later. Not affiliated with RME.")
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
            text: qsTr("Unable to open a browser. Address: %1").arg(root.unopened)
        }
    }

    PagePart {
        title: qsTr("Operation")

        Repeater {
            model: [
                Mixer.perStrip ? qsTr("Click the output below a strip to select another for its fader and pan.")
                               : qsTr("Click an output to display and edit its mix."),
                qsTr("Drag to adjust a fader. Hold Shift for fine adjustment."),
                Look.faderDoubleClick ? qsTr("Double-click a fader to set 0 dB, or a name to rename it.")
                                      : qsTr("Press Home on a fader to set 0 dB. Double-click a name to rename it."),
                qsTr("Right-click a strip for group and output assignments."),
                qsTr("Right-click a control and select Learn MIDI to map a controller."),
                qsTr("The mix remains active after the window is closed.")
            ]
            Words {
                required property string modelData
                text: modelData
            }
        }
    }

    PagePart {
        title: qsTr("Keyboard shortcuts")

        Repeater {
            model: [
                { keys: "X", does: qsTr("Switch between mixer and matrix") },
                { keys: "V", does: qsTr("Switch between mixer and meters") },
                { keys: "M", does: qsTr("Mixer") },
                { keys: "N", does: qsTr("Mini window on or off") },
                { keys: "1, 2, 3", does: qsTr("Show or hide a mixer row") },
                { keys: "\u2190 \u2192, Tab", does: qsTr("Next strip, next control in it") },
                { keys: "S", does: qsTr("Per-strip outputs on or off") },
                { keys: "C", does: qsTr("Show or hide the control room") },
                { keys: "D, O, B", does: qsTr("Dim, mono, Speaker B") },
                { keys: qsTr("Hold T"), does: qsTr("Talk") },
                { keys: "Ctrl+1 \u2026 8", does: qsTr("Recall a snapshot") },
                { keys: "Ctrl+Z", does: qsTr("Undo") },
                { keys: "Ctrl+Shift+Z", does: qsTr("Redo") },
                { keys: "K", does: qsTr("Card settings: clock, SPDIF, levels") },
                { keys: "Z", does: qsTr("Scale to the window on or off") },
                { keys: "Ctrl++, Ctrl+\u2212", does: qsTr("Zoom in or out") },
                { keys: "Ctrl+0", does: qsTr("Traditional size") },
                { keys: "F11", does: qsTr("Fullscreen on or off") },
                { keys: "Ctrl+,", does: qsTr("Settings") },
                { keys: "F1", does: qsTr("Help") },
                { keys: "Esc", does: qsTr("Close settings or help, leave fullscreen") }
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
