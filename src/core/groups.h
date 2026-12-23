// SPDX-License-Identifier: GPL-2.0-or-later
// Fader, mute and solo groups: which strips move together.
#pragma once

#include "core/mixer.h"

#include <array>
#include <compare>
#include <map>
#include <set>
#include <vector>

namespace hdsp {

enum class GroupKind { Fader, Mute, Solo };

struct Strip {
    Row row;
    int ch;
    auto operator<=>(const Strip &) const = default;
};

struct Groups {
    std::array<std::array<std::set<Strip>, kGroups>, 3> members; // by GroupKind, number
};

// Which other controls go along when a user sets one. It remembers the balance
// of the levels, so that they return to it from off or from the maximum for as
// long as nothing else changes them.
class GroupBalance {
public:
    // What else to set when a user sets id to value: ids and values for
    // Mixer::set. Call it before id is set.
    std::vector<Change> followers(const Mixer &, const Groups &, const ParamId &id, double value);
    // For another layout, where the same ids are other channels.
    void clear() { memories_.clear(); }

private:
    struct Level {
        double reference; // what the others are scaled from
        double last;      // what it should be now
    };
    // By the controls that move together, a linked pair by its first strip.
    std::map<std::set<ParamId>, std::map<ParamId, Level>> memories_;
};

} // namespace hdsp
