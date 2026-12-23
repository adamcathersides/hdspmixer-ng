// SPDX-License-Identifier: GPL-2.0-or-later
// A card with the largest layout there is, 64 inputs, playbacks and outputs. It
// only remembers its gains.
#pragma once

#include "card/backend.h"

#include <map>
#include <utility>

namespace hdsp {

class MadiCard : public CardBackend {
public:
    QString identity() const override { return QStringLiteral("sim-madi"); }
    QString displayName() const override { return QStringLiteral("Simulated MADI card"); }
    CardType type() const override { return CardType::Madi; }
    Speed speed() const override { return Speed::Single; }
    Expansion expansion() const override { return {}; }
    std::optional<int> readGain(int src, int dst) override
    {
        const auto gain = gains_.find({ src, dst });
        return gain == gains_.end() ? 0 : gain->second;
    }
    bool writeGain(int src, int dst, int value) override
    {
        gains_[{ src, dst }] = value;
        return true;
    }
    bool readMeters(const Layout &layout, Meters &meters) override
    {
        const size_t count = layout.inputs.size() + layout.playbacks.size() + layout.outputs.size();
        meters.peak.assign(count, 0.0f);
        meters.rms.assign(count, 0.0f);
        meters.over.assign(count, 0);
        return true;
    }

private:
    std::map<std::pair<int, int>, int> gains_;
};

} // namespace hdsp
