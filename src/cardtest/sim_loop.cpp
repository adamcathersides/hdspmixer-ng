// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardtest/sim_loop.h"

#include "card/alsa_card.h"
#include "core/gain.h"

#include <algorithm>
#include <array>

namespace hdsp {

SimLoop::SimLoop(CardType type, int rate, CardDriver driver)
    : type_(type), driver_(driver), rate_(rate)
{
    straightThrough();
}

void SimLoop::straightThrough()
{
    const Layout l = layout();
    for (size_t i = 0; i < std::min(l.playbacks.size(), l.outputs.size()); ++i)
        gains_[{ l.playbacks[i].hw + l.playbackOffset, l.outputs[i].hw }] = kHwUnity;
}

Speed SimLoop::speed() const
{
    return speedFromRate(rate_).value_or(Speed::Single);
}

std::optional<int> SimLoop::readGain(int src, int dst)
{
    if (!hasCrosspoint(type_, src, dst))
        return std::nullopt;
    const auto at = gains_.find({ src, dst });
    return at == gains_.end() ? 0 : at->second;
}

bool SimLoop::writeGain(int src, int dst, int value)
{
    if (!hasCrosspoint(type_, src, dst) || writesLeft == 0)
        return false;
    if (writesLeft > 0)
        --writesLeft;
    gains_[{ src, dst }] = value;
    return true;
}

bool SimLoop::readMeters(const Layout &asked, Meters &meters)
{
    std::array<uint32_t, 64> playbacks{}, outputs{};
    const auto raw = [](double level) {
        return uint32_t(std::clamp(level, 0.0, 1.0) * 8388607.0) << 8;
    };
    const Layout l = layout();
    const int channel = channel_ >= 0 && wrongChannel ? wrongChannel(channel_) : channel_;
    if (open_ && channel >= 0 && channel < int(l.playbacks.size())) {
        const Channel &from = l.playbacks[channel];
        playbacks[from.meter] = raw(amplitude_);
        for (const Channel &out : l.outputs) {
            const int dst = wrongOutput ? wrongOutput(out.hw) : out.hw;
            double level = readGain(from.hw + l.playbackOffset, dst).value_or(0) / double(kHwUnity);
            if (wrongLevel)
                level = wrongLevel(level);
            outputs[out.meter] = raw(amplitude_ * level);
        }
    }
    if (staleEvery && ++readings_ % staleEvery == 0)
        outputs[l.outputs[3].meter] = raw(0.007);
    fillMeters(asked, {}, { playbacks, {} }, { outputs, {} }, meters);
    return true;
}

int SimLoop::open(int rate, QString *error)
{
    close();
    const auto speed = speedFromRate(rate);
    if (busy > 0 || (onlyRate && rate != onlyRate) || !speed
        || !layoutFor(type_, *speed, {}, driver_)) {
        if (error)
            *error = busy > 0 ? QStringLiteral("Another program is using the card.")
                              : QStringLiteral("Invalid argument");
        busy = std::max(busy - 1, 0);
        return 0;
    }
    rate_ = rate;
    open_ = true;
    if (opensLoud)
        straightThrough();
    return int(layout().playbacks.size());
}

void SimLoop::play(int channel, double amplitude)
{
    channel_ = channel;
    amplitude_ = amplitude;
    loudest_ = std::max(loudest_, amplitude);
}

void SimLoop::close()
{
    open_ = false;
    channel_ = -1;
}

} // namespace hdsp
