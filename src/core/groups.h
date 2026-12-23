// SPDX-License-Identifier: GPL-2.0-or-later
// Fader, mute and solo groups: which strips move together.
#pragma once

#include "core/mixer.h"

#include <array>
#include <compare>
#include <functional>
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

// What else to set when a user sets id to value: ids and values for Mixer::set.
// base gives a control's value at the start of the gesture.
std::vector<Change> followers(const Mixer &, const Groups &, const ParamId &id, double value,
                              const std::function<double(const ParamId &)> &base);

} // namespace hdsp
