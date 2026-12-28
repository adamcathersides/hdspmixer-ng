// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick

// What the names in ALSA's driver are called here.
QtObject {
    readonly property var texts: ({
        "AutoSync": qsTr("External"), "Word": qsTr("Word clock"), "ADAT Sync": qsTr("ADAT sync"), "IEC958": qsTr("SPDIF"),
        "None": qsTr("None"), "Lo Gain": qsTr("Low gain"), "Hi Gain": qsTr("High gain"),
        "No Lock": qsTr("No lock"), "Lock": qsTr("Lock, not in sync"), "Sync": qsTr("In sync")
    })
    // An item of a choice
    function item(name: string): string {
        const rate = /^Internal ([0-9.]+) kHz$/.exec(name);
        return rate ? kHz(Number(rate[1]) * 1000) : texts[name] ?? name;
    }
    function kHz(rate: int): string {
        return qsTr("%1 kHz").arg(rate / 1000);
    }
    // A rate that is one of a list: "48000" or "None"
    function listed(name: string): string {
        return Number(name) > 0 ? kHz(Number(name)) : qsTr("None");
    }
}
