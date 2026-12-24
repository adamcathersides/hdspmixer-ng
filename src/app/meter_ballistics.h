// SPDX-License-Identifier: GPL-2.0-or-later
// How a meter moves: up at once, down at a steady rate, whatever the frame rate.
// And how its bar is cut into segments.
#pragma once

#include <algorithm>
#include <cmath>

namespace hdsp {

struct MeterStyle {
    enum Shows { Both, Peak, Rms }; // RMS bar, peak bar, both with a peak line; RMS bar

    Shows shows = Both;
    double rangeDb = 60.0;
    double fallDb = 23.7; // per second
    double holdSeconds = 1.5;
    double rmsGainDb = 0.0;
    bool segments = false;

    bool operator==(const MeterStyle &) const = default;
};

struct MeterBallistics {
    // Parts of the meter's length, 0..1.
    double bar = 0.0, hold = 0.0;
    double heldFor = 0.0; // seconds since the peak

    static double fraction(double level, double rangeDb, double gainDb = 0.0)
    {
        if (!(level > 0.0))
            return 0.0;
        return std::clamp(1.0 + (20.0 * std::log10(level) + gainDb) / rangeDb, 0.0, 1.0);
    }

    // barNow and holdNow are such parts, too.
    void advance(double barNow, double holdNow, double seconds, const MeterStyle &style)
    {
        bar = std::max(barNow, bar - seconds * style.fallDb / style.rangeDb);
        if (holdNow >= hold - 1e-9) { // restyle does not calculate exactly
            hold = holdNow;
            heldFor = 0.0;
            return;
        }
        const double falling = std::max(0.0, heldFor + seconds - style.holdSeconds);
        heldFor = std::min(heldFor + seconds, style.holdSeconds);
        hold = std::max(holdNow, hold - falling * style.fallDb / style.rangeDb);
    }

    // For another style: the bar starts anew, a held peak keeps its level.
    void restyle(const MeterStyle &before, const MeterStyle &now)
    {
        bar = 0.0;
        hold = now.shows == MeterStyle::Rms || hold <= 0.0
            ? 0.0
            : std::max(0.0, 1.0 - (1.0 - hold) * before.rangeDb / now.rangeDb);
    }

    // Whether advancing changes nothing, ever.
    bool settled(double barNow, double holdNow) const { return bar == barNow && hold == holdNow; }
};

// Equal steps with gaps between them, in device pixels, counted from the bottom.
// They have the same size in meters of every length, so that rows of different
// heights look alike.
struct MeterSegments {
    int height = 3, gap = 1, count = 0;
    int foot = 0; // a dark part of each segment, below its height, instead of the gap

    static MeterSegments of(int length, double pixelRatio)
    {
        const int step = std::max(3, int(std::lround(4 * pixelRatio)));
        const int gap = std::max(1, int(std::lround(pixelRatio)));
        return { step - gap, gap, (std::max(length, 0) + gap) / step };
    }
    // As high in all, but half of each is dark, and they touch.
    static MeterSegments shaded(int length, double pixelRatio)
    {
        const int half = std::max(1, int(std::lround(2 * pixelRatio)));
        return { half, half, std::max(length, 0) / (2 * half), half };
    }
    int lit(double part) const { return int(std::lround(part * count)); }
    // The upper edge of the nth segment, from 1.
    int top(int nth) const { return nth > 0 ? nth * (height + gap) - gap + foot : 0; }
    int length() const { return top(count); }
};

} // namespace hdsp
