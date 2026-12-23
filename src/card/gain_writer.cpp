// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/gain_writer.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace hdsp {
namespace {

constexpr int kUnknown = -1;

} // namespace

GainWriter::GainWriter(CardBackend &card)
    : card_(card), known_(kMaxSources * kMaxDestinations, kUnknown),
      tied_(known_.size(), kNone)
{
}

const int *GainWriter::known(int src, int dst) const
{
    if (src < 0 || src >= kMaxSources || dst < 0 || dst >= kMaxDestinations)
        return nullptr;
    return &known_[src * kMaxDestinations + dst];
}

int *GainWriter::known(int src, int dst)
{
    return const_cast<int *>(std::as_const(*this).known(src, dst));
}

void GainWriter::seed(const std::vector<GainWrite> &atCard)
{
    std::fill(known_.begin(), known_.end(), kUnknown);
    for (const GainWrite &g : atCard)
        if (int *value = known(g.src, g.dst))
            *value = g.value;
    std::fill(tied_.begin(), tied_.end(), kNone);
}

void GainWriter::tie(int src, int dst1, int dst2)
{
    const int *first = known(src, dst1), *second = known(src, dst2);
    if (!first || !second)
        return;
    tied_[first - known_.data()] = dst2;
    tied_[second - known_.data()] = dst1;
}

bool GainWriter::isTied(int src, int dst) const
{
    const int *value = known(src, dst);
    return value && tied_[value - known_.data()] != kNone;
}

void GainWriter::forget(int src, int dst)
{
    if (int *value = known(src, dst))
        *value = kUnknown;
}

int GainWriter::flush(const std::vector<GainWrite> &wanted)
{
    for (const GainWrite &g : wanted) {
        int *value = known(g.src, g.dst);
        if (!value || *value == g.value)
            continue;
        int &tied = tied_[value - known_.data()];
        if (tied == kNone)
            continue;
        int *other = known(g.src, tied);
        *value = *other = kUnknown;
        tied = tied_[other - known_.data()] = kNone;
    }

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

// Crosspoints no card has are left out, as in flush.
bool GainWriter::holds(const std::vector<GainWrite> &wanted) const
{
    return std::all_of(wanted.begin(), wanted.end(), [this](const GainWrite &g) {
        const int *value = known(g.src, g.dst);
        return !value || *value == g.value;
    });
}

bool GainWriter::expects(const GainWrite &atCard, int seen) const
{
    const int *value = known(atCard.src, atCard.dst);
    if (!value || *value == kUnknown || std::abs(*value - atCard.value) <= 1)
        return true;
    return tied_[value - known_.data()] != kNone && std::abs(*value - seen) <= 1;
}

} // namespace hdsp
