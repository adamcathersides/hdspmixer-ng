// SPDX-License-Identifier: GPL-2.0-or-later
// How a meter moves: up at once, down at a steady rate, whatever the frame rate.
#pragma once

#include <algorithm>
#include <cmath>

namespace hdsp {

struct MeterBallistics {
    static constexpr double kFallDb = 27.0;     // per second
    static constexpr double kHoldFallDb = 30.0; // per second
    static constexpr double kHoldSeconds = 1.5;

    // Parts of the meter's length, 0..1.
    double bar = 0.0, hold = 0.0;
    double heldFor = 0.0; // seconds since the peak

    static double fraction(double level, double rangeDb)
    {
        if (!(level > 0.0))
            return 0.0;
        return std::clamp(1.0 + 20.0 * std::log10(level) / rangeDb, 0.0, 1.0);
    }

    // rms and peak are such parts, too.
    void advance(double rms, double peak, double seconds, double rangeDb)
    {
        bar = std::max(rms, bar - seconds * kFallDb / rangeDb);
        if (peak >= hold) {
            hold = peak;
            heldFor = 0.0;
            return;
        }
        const double falling = std::max(0.0, heldFor + seconds - kHoldSeconds);
        heldFor = std::min(heldFor + seconds, kHoldSeconds);
        hold = std::max(peak, hold - falling * kHoldFallDb / rangeDb);
    }

    // Whether advancing changes nothing, ever.
    bool settled(double rms, double peak) const { return bar == rms && hold == peak; }
};

} // namespace hdsp
