// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/target.h"

namespace hdsp {
namespace {

std::string pathOf(const Action &action)
{
    const bool slotIsGood = action.slot >= 0 && action.slot < kSnapshotSlots;
    const std::string snapshot = "/snapshot/" + std::to_string(action.slot + 1);
    switch (action.what) {
    case Action::RecallSnapshot: return slotIsGood ? snapshot + "/recall" : "";
    case Action::StoreSnapshot: return slotIsGood ? snapshot + "/store" : "";
    case Action::Undo: return action.slot == 0 ? "/undo" : "";
    case Action::Redo: return action.slot == 0 ? "/redo" : "";
    }
    return {};
}

} // namespace

std::string toPath(const Target &target)
{
    if (const ParamId *id = std::get_if<ParamId>(&target))
        return toPath(*id);
    return pathOf(std::get<Action>(target));
}

std::optional<Target> targetFromPath(std::string_view path)
{
    if (const std::optional<ParamId> id = fromPath(path))
        return *id;
    for (Action::Do what : { Action::Undo, Action::Redo })
        if (path == pathOf({ what }))
            return Action{ what };
    for (Action::Do what : { Action::RecallSnapshot, Action::StoreSnapshot })
        for (int slot = 0; slot < kSnapshotSlots; ++slot)
            if (path == pathOf({ what, slot }))
                return Action{ what, slot };
    return std::nullopt;
}

} // namespace hdsp
