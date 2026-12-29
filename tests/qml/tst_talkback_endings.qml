// SPDX-License-Identifier: GPL-2.0-or-later
// All that ends a talk while it is held, with each way to hold it.
import QtQuick
import QtTest
import Hdspmixer
import Rig

TalkbackCase {
    name: "TalkbackEndings"

    function test_endings_data() {
        const rows = [];
        for (const ending of Object.keys(endings()))
            for (const way of ways)
                rows.push({ tag: ending + ", " + way, ending: ending, way: way });
        return rows;
    }
    function test_endings(data) {
        assign();
        const hold = holds()[data.way];
        hold.press();
        verifyTalks();
        endings()[data.ending]();
        tryVerify(() => !Mixer.talkback);
        verifySilent();
        if (main.active)
            hold.goOn(); // still down
        wait(50);
        verifySilent();
        hold.release();
        wait(20);
        verifySilent();
    }
}
