// SPDX-License-Identifier: GPL-2.0-or-later
// Plays a sine on one playback channel of the card, and silence on the others.
#pragma once

#include <QString>

namespace hdsp {

inline constexpr double kToneHz = 997.0; // meets another part of its wave each time

class TestTone {
public:
    virtual ~TestTone() = default;
    // Takes the card for itself and plays silence. The number of its channels at that
    // rate, or 0 with the reason in error. Closes what was open.
    virtual int open(int rate, QString *error) = 0;
    // amplitude is 0..1. A channel of -1 is silence on all.
    virtual void play(int channel, double amplitude) = 0;
    virtual bool playing() const = 0; // false after an error
    virtual void close() = 0;
};

} // namespace hdsp
