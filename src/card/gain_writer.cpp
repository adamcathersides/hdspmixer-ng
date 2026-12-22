// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/gain_writer.h"

#include <algorithm>

namespace hdsp {
namespace {

// The largest numbering of any card, the HDSPe's.
constexpr int kSources = 128, kDestinations = 64;
constexpr int kUnknown = -1;

} // namespace

GainWriter::GainWriter(CardBackend &card)
    : card_(card), known_(kSources * kDestinations, kUnknown)
{
}

int *GainWriter::known(int src, int dst)
{
    if (src < 0 || src >= kSources || dst < 0 || dst >= kDestinations)
        return nullptr;
    return &known_[src * kDestinations + dst];
}

void GainWriter::seed(const std::vector<GainWrite> &atCard)
{
    std::fill(known_.begin(), known_.end(), kUnknown);
    for (const GainWrite &g : atCard)
        if (int *value = known(g.src, g.dst))
            *value = g.value;
}

int GainWriter::flush(const std::vector<GainWrite> &wanted)
{
    int written = 0;
    for (const GainWrite &g : wanted) {
        int *value = known(g.src, g.dst);
        if (!value || *value == g.value)
            continue;
        const bool ok = card_.writeGain(g.src, g.dst, g.value);
        *value = ok ? g.value : kUnknown;
        written += ok;
    }
    return written;
}

} // namespace hdsp
