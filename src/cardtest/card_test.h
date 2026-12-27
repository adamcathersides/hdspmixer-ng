// SPDX-License-Identifier: GPL-2.0-or-later
// Checks a card by itself: plays a quiet tone on each playback channel, sends it to every
// output, each at a level of its own, and looks at the card's meters. No cables needed.
#pragma once

#include "card/backend.h"
#include "cardtest/tone.h"

#include <QStringList>

#include <functional>

namespace hdsp {

struct CardTestOptions {
    int rate = 48000; // of the card before the test, which it has again afterwards
    bool otherRates = true;
    // Waits so many milliseconds. False to end the test early.
    std::function<bool(int ms)> wait;
    std::function<void(const QString &)> progress = [](const QString &) { };
};

struct CardTestResult {
    int passed = 0, failed = 0;
    bool finished = false; // not interrupted, and the card and the tone stayed
    bool restored = false; // all levels are as they were before
    QStringList lines;     // what was tested, and what is wrong
    // Every meter that was not silent, by the driver's number: enough to find out what is
    // wrong with our tables without the card.
    QStringList measurements;
};

// Leaves the levels of the card as they were, however it ends.
CardTestResult testCard(CardBackend &, TestTone &, const CardTestOptions &);

} // namespace hdsp
