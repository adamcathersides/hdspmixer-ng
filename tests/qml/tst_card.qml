// SPDX-License-Identifier: GPL-2.0-or-later
// The page with the card's own settings, and the clock in the status bar.
import QtQuick
import QtTest
import Hdspmixer
import Rig

WindowCase {
    id: root
    name: "Card"

    function page() { return child("cardPage"); }
    function open() {
        keyClick(Qt.Key_K);
        tryCompare(page(), "opacity", 1);
        waitForRendering(main.contentItem, 200);
    }
    function reveal(name) {
        const item = child(name);
        verify(item, name);
        page().reveal(item);
        waitForRendering(main.contentItem, 200);
        return item;
    }
    function click(name) { mouseClick(reveal(name)); }
    // The page has to have scrolled there by itself.
    function answer(button) {
        tryVerify(() => child(button) !== null);
        const bottom = () => child(button).mapToItem(page(), 0, child(button).height).y;
        tryVerify(() => bottom() > 44 && bottom() <= page().height);
        waitForRendering(main.contentItem, 100);
        mouseClick(child(button));
        tryVerify(() => child(button) === null);
    }

    function test_openAndClose() {
        verify(!page().visible);
        mouseClick(child("card"));
        tryCompare(page(), "opacity", 1);
        keyClick(",", Qt.ControlModifier); // one page at a time
        tryCompare(page(), "visible", false);
        verify(child("settingsPage").open);
        keyClick(Qt.Key_K);
        tryCompare(child("settingsPage"), "visible", false);
        verify(page().open);
        keyClick(Qt.Key_Escape);
        tryCompare(page(), "visible", false);
    }
    function test_narrowWindow() {
        main.width = 640;
        tryCompare(child("card"), "visible", false);
        mouseClick(child("status"));
        tryVerify(() => page().open);
    }

    function test_clockAsksFirst() {
        open();
        verify(child("Sample Clock Source=3").on);
        click("Sample Clock Source=2");
        tryVerify(() => child("cardQuestion") !== null);
        verify(child("cardQuestion").text.includes("interrupts audio"));
        compare(Rig.cardSetting("Sample Clock Source"), 3);
        answer("cardQuestionNo");
        compare(Rig.cardSetting("Sample Clock Source"), 3);
        verify(!child("forgetCard").enabled);

        click("Sample Clock Source=2");
        answer("cardQuestionYes");
        tryVerify(() => child("Sample Clock Source=2").on);
        compare(Rig.cardSetting("Sample Clock Source"), 2);
        tryCompare(child("status"), "text", Mixer.cardName + ", 44.1 kHz, internal clock");
        tryCompare(child("forgetCard"), "enabled", true);
        click("forgetCard");
        tryCompare(child("forgetCard"), "enabled", false);
    }
    // The present one again is no change.
    function test_nothingToAsk() {
        open();
        click("Sample Clock Source=3");
        wait(50);
        compare(child("cardQuestion"), null);
    }
    // Moving through the choices must not interrupt anything.
    function test_arrowsOnlyMove() {
        open();
        child("Sample Clock Source=3").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        verify(child("Sample Clock Source=4").activeFocus);
        keyClick(Qt.Key_Up);
        verify(child("Sample Clock Source=1").activeFocus);
        compare(child("cardQuestion"), null);
        compare(Rig.cardSetting("Sample Clock Source"), 3);
    }
    // Closing the page is no yes.
    function test_closingForgetsTheQuestion() {
        open();
        click("Sample Clock Source=2");
        tryVerify(() => child("cardQuestion") !== null);
        keyClick(Qt.Key_Escape);
        tryCompare(page(), "visible", false);
        open();
        compare(child("cardQuestion"), null);
        compare(Rig.cardSetting("Sample Clock Source"), 3);
    }

    function test_switchesAndSpdif() {
        open();
        click("IEC958 Professional Bit");
        tryVerify(() => child("IEC958 Professional Bit").on);
        compare(Rig.cardSetting("IEC958 Professional Bit"), 1);
        click("IEC958 Input Connector=0");
        tryVerify(() => child("IEC958 Input Connector=0").on);
        compare(Rig.cardSetting("IEC958 Input Connector"), 0);
    }

    function test_onlyWhatTheCardHas() {
        open();
        verify(!child("DA Gain").visible);
        verify(!child("ADAT Lock Status").visible);
        verify(child("ADAT Lock Status 3").visible);
        verify(!child("noCardSettings").visible);
    }
    function test_louderAsks() {
        Rig.stop();
        tryCompare(Mixer, "connected", false);
        Rig.startAnalog();
        tryCompare(main, "ready", true);
        open();
        click("DA Gain=2"); // quieter
        tryVerify(() => child("DA Gain=2").on);
        click("DA Gain=0");
        tryVerify(() => child("cardQuestion") !== null);
        compare(Rig.cardSetting("DA Gain"), 2);
        answer("cardQuestionYes");
        tryVerify(() => child("DA Gain=0").on);
        click("Phones Gain=0");
        tryVerify(() => child("cardQuestion") !== null);
        answer("cardQuestionNo");
        compare(Rig.cardSetting("Phones Gain"), 1);
        click("AD Gain=0");
        tryVerify(() => child("AD Gain=0").on);
    }

    function test_refused() {
        ignoreWarning(/The mixer service says/);
        open();
        Rig.refuseCard(true);
        click("IEC958 Input Connector=0");
        tryVerify(() => child("hint").text.includes("did not accept"));
        verify(child("IEC958 Input Connector=1").on);
        Rig.refuseCard(false);
    }
    // hdspconf, or alsamixer
    function test_changedElsewhere() {
        open();
        Rig.putCard("IEC958 Input Connector", 2);
        tryVerify(() => child("IEC958 Input Connector=2").on);
        verify(!child("forgetCard").enabled);
    }

    function test_externalClock() {
        open();
        click("Sample Clock Source=0");
        answer("cardQuestionYes");
        tryCompare(child("status"), "text", Mixer.cardName + ", 48 kHz, clock: ADAT1");
        verify(Mixer.card.synced);
        verify(child("status").visible && child("hint").color === Theme.dim);
        compare(child("ADAT Lock Status 1").text, "In sync");

        Rig.putCard("ADAT Lock Status", 0, 1); // the cable
        tryCompare(Mixer.card, "synced", false);
        compare(child("hint").text, "The external clock is not in sync. See Card.");
        verify(child("hint").color === Theme.warning);
        compare(child("ADAT Lock Status 1").text, "No lock");
        Rig.putCard("ADAT Lock Status", 2, 1);
        tryCompare(Mixer.card, "synced", true);
        Rig.putCard("AutoSync Reference", 3);
        tryCompare(Mixer.card, "synced", false);
    }

    function test_noneOfAnHdspe() {
        Rig.stop();
        tryCompare(Mixer, "connected", false);
        Rig.startMadi();
        tryCompare(main, "ready", true);
        open();
        verify(child("noCardSettings").visible);
        verify(!child("Sample Clock Source").visible);
        verify(!child("status").text.includes("clock"));
    }
}
