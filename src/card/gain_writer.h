// SPDX-License-Identifier: GPL-2.0-or-later
// Writes only the gains that differ from what the card holds.
#pragma once

#include "card/backend.h"
#include "core/mixer.h"

#include <vector>

namespace hdsp {

class GainWriter {
public:
    explicit GainWriter(CardBackend &);

    // What the card already holds. Replaces everything known before.
    void seed(const std::vector<GainWrite> &atCard);
    // The card holds something else than seeded at these two crosspoints of one
    // source. That is left alone until one of them is to change; then both are
    // written. Lasts until the next seed.
    void tie(int src, int dst1, int dst2);
    bool isTied(int src, int dst) const;
    // The next flush writes this crosspoint, and the one it is tied to.
    void forget(int src, int dst);
    // Writes what differs or is unknown and returns how many writes succeeded.
    // A failed one leaves the crosspoint unknown, so the next flush writes it.
    int flush(const std::vector<GainWrite> &wanted);
    // Whether the card is known to hold these. False after a failed write.
    bool holds(const std::vector<GainWrite> &wanted) const;
    // Whether this could be what we left at the card, give or take a rounding.
    // seen is what the mixer makes of the value: for a tied crosspoint, that is
    // what was seeded. Unknown ones may hold anything.
    bool expects(const GainWrite &atCard, int seen) const;

private:
    // The known value of a crosspoint, or null if no card has it.
    int *known(int src, int dst);
    const int *known(int src, int dst) const;

    static constexpr int kNone = -1;

    CardBackend &card_;
    std::vector<int> known_; // by source, then destination
    std::vector<int> tied_;  // the destination each is tied to, or kNone
};

} // namespace hdsp
