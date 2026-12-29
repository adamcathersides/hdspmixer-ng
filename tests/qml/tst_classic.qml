// SPDX-License-Identifier: GPL-2.0-or-later
// What the classic theme does differently from the others, besides its colours.
import QtQuick
import QtTest
import Hdspmixer
import Rig

StripScene {
    id: scene

    StripCase {
        name: "Classic"
        mixer: scene.mixer
        theme: "classic"

        readonly property list<string> others: ["dark", "light", "contrast", "solarizedDark", "solarizedLight"]


        // After the last frame of the card itself.
        function quiet() {
            Rig.meter(0, 0);
            wait(200);
            Mixer.meters.clearHeld();
        }

        function test_peakBox() {
            quiet();
            const box = control(0, 1, "peakBox"), light = findChild(box, "overLight");
            verify(box.visible);
            verify(box.y + box.parent.parent.y + box.height < control(0, 1, "fader").parent.y);
            compare(box.text, "-\u221e");
            Rig.meter(1, 0.5);
            compare(box.text, "-6.0");
            compare(control(0, 0, "peakBox").text, "-\u221e");
            Rig.meter(1, 0.1); // the highest stays
            compare(box.text, "-6.0");
            verify(!light.visible);
            Rig.meter(1, 1, true);
            compare(box.text, "Ovr");
            verify(light.visible);
            Rig.meter(1, 0.1);
            compare(box.text, "Ovr");
            verify(!control(0, 1, "meter").overLight); // one light is enough
            mouseClick(box);
            compare(box.text, "-20.0");
            verify(!light.visible);
        }

        function test_peakBoxesOfALinkedPair() {
            quiet();
            Mixer.set("/output/1/link", 1);
            tryVerify(() => pair(2, 0).joined);
            const left = control(2, 0, "peakBox"), right = control(2, 0, "partnerPeakBox");
            const first = Mixer.inputs.count + Mixer.playbacks.count;
            Rig.meter(first, 0.5);
            Rig.meter(first + 1, 0.25);
            compare([left.text, right.text], ["-6.0", "-12.0"]);
            verify(left.visible && right.visible && left.x + left.width < right.x);
        }

        // In every theme, unless it is switched off
        function test_peakReadout_data() { return ["classic", ...others].map(name => ({ tag: name })); }
        function test_peakReadout(data) {
            Look.theme = data.tag;
            tryVerify(() => control(0, 0, "peakBox") !== null);
            verify(!control(0, 0, "meter").overLight);
            const height = control(0, 0, "fader").height;
            Look.peakReadout = false;
            tryVerify(() => control(0, 0, "peakBox") === null);
            verify(control(0, 0, "meter").overLight);
            verify(control(0, 0, "fader").height > height);
            Look.peakReadout = true;
            verify(control(0, 0, "peakBox") !== null);
            Look.theme = "classic";
        }

        // There the over light is on the meter, and a fader is as long as in any theme.
        function test_lowWindow() {
            for (const role of [["main", 0], ["phones1", 1]])
                Mixer.setRole(role[1], role[0]);
            tryVerify(() => Mixer.mainPair === 0 && mixer.badgeRoom > 0);
            for (let height = 600; height < 760; height += 5) {
                mixer.height = height;
                Look.theme = "classic";
                const boxes = mixer.peakBoxes;
                for (const row of [0, 1, 2]) {
                    const fader = control(row, 0, "fader");
                    verify(fader.travel >= 84, height + ": " + fader.travel);
                    tryVerify(() => control(row, 0, "peakBox") !== null === boxes);
                    compare(control(row, 0, "meter").overLight, !boxes);
                    if (boxes)
                        continue;
                    const travel = fader.travel;
                    Look.theme = "dark";
                    verify(travel >= control(row, 0, "fader").travel);
                    Look.theme = "classic";
                }
            }
            verify(mixer.peakBoxes);
            mixer.height = 640; // about that of 1280 x 720
            verify(!mixer.peakBoxes);
            mixer.toggleRow(1); // more room for the others
            verify(mixer.peakBoxes);
        }

        // M is yellow and S is red while the master switch keeps them from doing anything. In
        // the other themes they have less of their colour then.
        function test_mastersOff() {
            const mute = control(0, 0, "mute"), solo = control(0, 1, "solo");
            Mixer.set("/input/1/mute", 1);
            Mixer.set("/input/2/solo", 1);
            verify(Qt.colorEqual(mute.onColor, Theme.mute) && Qt.colorEqual(solo.onColor, Theme.solo));
            Mixer.set("/master/mute", 0);
            verify(mute.on && Qt.colorEqual(mute.onColor, Theme.muteIdle));
            verify(Qt.colorEqual(solo.onColor, Theme.solo));
            Mixer.set("/master/solo", 0);
            verify(solo.on && Qt.colorEqual(solo.onColor, Theme.soloIdle));
            verify(!Qt.colorEqual(Theme.mute, Theme.muteIdle) && !Qt.colorEqual(Theme.solo, Theme.soloIdle));
            for (const name of others) {
                Look.theme = name;
                verify(Qt.colorEqual(mute.onColor, Theme.muteIdle) && Qt.colorEqual(solo.onColor, Theme.soloIdle), name);
                verify(!Qt.colorEqual(Theme.mute, Theme.muteIdle) && !Qt.colorEqual(Theme.solo, Theme.soloIdle), name);
            }
            Look.theme = "classic";
        }

        // The cap is small, what one can grab is not.
        function test_grabArea_data() {
            return [900, 1280, 1700, 1920, 3440].map(width => ({ tag: width, width: width }));
        }
        function test_grabArea(data) {
            mixer.width = data.width;
            Mixer.set("/input/3/link", 1);
            tryVerify(() => pair(0, 1).joined);
            for (const channel of [0, 2]) {
                const fader = control(0, channel, "fader"), meter = control(0, channel, "meter");
                verify(fader.x >= 0);
                verify(fader.x + fader.width <= meter.x);
                verify(findChild(fader, "handle").width === 23);
                const width = fader.width;
                Look.theme = "dark";
                verify(width >= control(0, channel, "fader").width);
                Look.theme = "classic";
            }
            // At its edge, well beside the cap
            const fader = control(0, 0, "fader"), before = fader.position;
            mousePress(fader, 1, fader.height / 2);
            mouseMove(fader, 1, fader.height / 2 - 20);
            mouseRelease(fader, 1, fader.height / 2 - 20);
            verify(fader.position > before);
        }

        // Everything in a strip has its own place.
        function test_nothingOverlaps_data() { return test_grabArea_data(); }
        function test_nothingOverlaps(data) {
            mixer.width = data.width;
            Mixer.set("/output/3/link", 1);
            tryVerify(() => pair(2, 1).joined);
            for (const [row, channel] of [[0, 0], [2, 0], [2, 2]]) {
                const s = strip(row, channel), names = ["name", "pan", "peakBox", "fader", "level", "mute"];
                let bottom = 0;
                for (const name of names) {
                    const item = findChild(s, name);
                    if (!item.visible)
                        continue;
                    const y = item.mapToItem(s, 0, 0).y;
                    verify(y >= bottom, name);
                    bottom = y + item.height;
                }
                const last = findChild(s, s.stereo ? "partnerMeter" : "meter");
                verify(last.x + last.width <= s.width - 4);
            }
        }

        // A long name is narrowed, but not without end.
        function test_longNames() {
            const name = control(0, 0, "name");
            Mixer.rename(0, 0, "Vox");
            compare([name.textSize, name.squeeze, name.truncated], [12, 1, false]);
            Mixer.rename(0, 0, "Speakers B L");
            compare(name.textSize, 11);
            verify(name.squeeze < 1 && name.squeeze > 0.75 && !name.truncated);
            Mixer.rename(0, 0, "Headphones in the hall L");
            compare(name.squeeze, 0.75);
            verify(name.truncated);
        }

        // The frame around the selected output lies outside of it, and is not cut off.
        function test_frame() {
            for (const width of [1700, 900]) {
                mixer.width = width;
                const list = mixer.rows[2].list, view = list.parent;
                compare(list.mapToItem(mixer, 0, 0).x, mixer.labelWidth);
                compare(view.x + 2, mixer.rows[2].labelWidth);
                verify(view.clip && !list.clip);
            }
        }
    }
}
