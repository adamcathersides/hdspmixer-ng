// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick

// The group whose strips are to stand out: the one the user is at in GroupGrid.
QtObject {
    property string kind // "fader", "mute", "solo"
    property int group: -1 // from 0; -1 for none

    function has(strip: StripData): bool {
        if (group < 0 || !strip)
            return false;
        const groups = kind === "fader" ? strip.faderGroups : kind === "mute" ? strip.muteGroups : strip.soloGroups;
        return groups & 1 << group;
    }
}
