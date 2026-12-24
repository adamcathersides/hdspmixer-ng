// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/sim_card.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>

namespace hdsp {
namespace {

constexpr int kPlaybackOffset = 26;
constexpr int kLiveInputs = 10, kLivePlaybacks = 8;

struct Level {
    double peak, rms;
};

// A music-like signal: a decaying beat under a slow swell, different for each
// voice. Peak stays within 0.05..0.8.
Level signalAt(int voice, double seconds)
{
    const double beat = std::exp(-4.0 * std::fmod(seconds * 2.0 + voice * 0.37, 1.0));
    const double swell = 0.5 + 0.5 * std::sin(seconds * (0.3 + 0.07 * voice) + voice);
    const double peak = 0.05 + swell * (0.25 + 0.5 * beat);
    return { peak, 0.6 * peak };
}

} // namespace

SimCard::SimCard()
{
    for (int ch = 0; ch < kDestinations; ++ch)
        gains_[kPlaybackOffset + ch][ch] = kHwUnity;
    timer_.start();
    clock_ = [this] { return timer_.nsecsElapsed() * 1e-9; };
}

QString SimCard::identity() const
{
    return QStringLiteral("sim-9652");
}

QString SimCard::displayName() const
{
    return QStringLiteral("Simulated HDSP 9652");
}

std::optional<int> SimCard::readGain(int src, int dst)
{
    if (!present_ || src < 0 || src >= kSources || dst < 0 || dst >= kDestinations)
        return std::nullopt;
    return gains_[src][dst];
}

bool SimCard::writeGain(int src, int dst, int value)
{
    if (failWrites_ || value < 0 || value > 65535 || !readGain(src, dst))
        return false;
    gains_[src][dst] = value;
    ++writeCount_;
    return true;
}

bool SimCard::readMeters(const Layout &layout, Meters &meters)
{
    if (!present_)
        return false;

    const size_t inputs = layout.inputs.size(), playbacks = layout.playbacks.size();
    const size_t total = inputs + playbacks + layout.outputs.size();
    meters.peak.assign(total, 0.0f);
    meters.rms.assign(total, 0.0f);
    meters.over.assign(total, 0);

    const double now = clock_();
    for (size_t i = 0; i < inputs + playbacks; ++i) {
        const bool input = i < inputs;
        const int ch = int(input ? i : i - inputs);
        if (ch >= (input ? kLiveInputs : kLivePlaybacks))
            continue;
        const Level level = signalAt(input ? ch : kLiveInputs + ch, now);
        meters.peak[i] = float(level.peak);
        meters.rms[i] = float(level.rms);
    }

    // Each output is the power sum of what the gain table sends to it.
    for (size_t o = 0; o < layout.outputs.size(); ++o) {
        const int dst = layout.outputs[o].hw;
        double peak = 0.0, rms = 0.0;
        for (size_t i = 0; i < inputs + playbacks; ++i) {
            const int src = i < inputs ? layout.inputs[i].hw
                                       : layout.playbacks[i - inputs].hw + layout.playbackOffset;
            const double gain = readGain(src, dst).value_or(0) / double(kHwUnity);
            peak += std::pow(meters.peak[i] * gain, 2);
            rms += std::pow(meters.rms[i] * gain, 2);
        }
        const size_t at = inputs + playbacks + o;
        // The louder, the longer: up to 15 samples in a row, as the card counts them.
        meters.over[at] = uint8_t(std::clamp(std::ceil((std::sqrt(peak) - 1.0) * 20.0), 0.0, 15.0));
        meters.peak[at] = float(std::min(std::sqrt(peak), 1.0));
        meters.rms[at] = outputRms_ ? float(std::min(std::sqrt(rms), 1.0)) : meters.peak[at];
    }
    return true;
}

void SimCard::setSpeed(Speed speed)
{
    if (speed == Speed::Quad || speed == speed_)
        return;
    speed_ = speed;
    emit speedChanged();
}

void SimCard::setPresent(bool present)
{
    if (present == present_)
        return;
    present_ = present;
    if (!present) {
        emit lost();
        return;
    }
    gains_ = {};
    emit found();
}

} // namespace hdsp
