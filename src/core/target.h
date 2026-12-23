// SPDX-License-Identifier: GPL-2.0-or-later
// What a knob, a button or a message can be for: a control, or something to do.
#pragma once

#include "core/param.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace hdsp {

inline constexpr int kSnapshotSlots = 8;

struct Action {
    enum Do { RecallSnapshot, StoreSnapshot, Undo, Redo } what;
    int slot = 0; // of the snapshot, 0-based; 0 for the others
    auto operator<=>(const Action &) const = default;
};
using Target = std::variant<ParamId, Action>;

// "/snapshot/1/recall", "/snapshot/1/store", "/undo", "/redo", or a control's path.
// Empty if there is no such thing.
std::string toPath(const Target &);
// Exact inverse; nullopt for anything toPath does not produce.
std::optional<Target> targetFromPath(std::string_view);

} // namespace hdsp
