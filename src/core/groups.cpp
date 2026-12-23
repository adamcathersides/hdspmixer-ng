// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/groups.h"

#include <cmath>

namespace hdsp {
namespace {

// The controls of the other strips that follow id.
std::vector<ParamId> members(const Mixer &mixer, const Groups &groups, const ParamId &id)
{
    GroupKind kind;
    Kind onOff;
    switch (id.kind) {
    case Kind::SendLevel:
    case Kind::OutputLevel: kind = GroupKind::Fader, onOff = Kind::FaderGroup; break;
    case Kind::Mute: kind = GroupKind::Mute, onOff = Kind::MuteGroup; break;
    case Kind::Solo: kind = GroupKind::Solo, onOff = Kind::SoloGroup; break;
    default: return {};
    }
    if (!mixer.get(id))
        return {};

    const Strip moved{ id.row, id.ch };
    // While two strips are linked they are one: in every group that either is in.
    const Strip partner =
        mixer.get({ Kind::Link, id.row, id.ch }) == 1.0 ? Strip{ id.row, id.ch ^ 1 } : moved;
    std::set<Strip> others;
    for (int number = 0; number < kGroups; ++number) {
        const std::set<Strip> &group = groups.members[size_t(kind)][size_t(number)];
        if ((group.contains(moved) || group.contains(partner))
            && mixer.get({ onOff, {}, number }) != 0.0)
            others.insert(group.begin(), group.end());
    }
    others.erase(moved);
    others.erase(partner); // it moves along anyway

    std::vector<ParamId> targets;
    for (const Strip &strip : others) {
        ParamId target = id;
        target.row = strip.row;
        target.ch = strip.ch;
        // Sends move sends and outputs move outputs; outputs have no mute or solo.
        if (mixer.get(target))
            targets.push_back(target);
    }
    return targets;
}

} // namespace

std::vector<Change> GroupBalance::followers(const Mixer &mixer, const Groups &groups,
                                            const ParamId &id, double value)
{
    std::vector<Change> changes;
    if (!std::isfinite(value))
        return changes;
    value = limited(id.kind, value);
    const bool level = id.kind == Kind::SendLevel || id.kind == Kind::OutputLevel;

    // A balance counts only while every level is where it was left.
    if (level)
        std::erase_if(memories_, [&](const auto &memory) {
            for (const auto &[control, kept] : memory.second)
                if (mixer.get(control) != kept.last)
                    return true;
            return false;
        });

    const std::vector<ParamId> targets = members(mixer, groups, id);
    if (!level) {
        for (const ParamId &target : targets)
            changes.push_back({ target, value });
        return changes;
    }
    if (targets.empty())
        return changes;

    std::set<ParamId> set(targets.begin(), targets.end());
    set.insert(id);
    std::map<ParamId, Level> levels;
    if (const auto it = memories_.find(set); it != memories_.end())
        levels = it->second;
    else
        for (const ParamId &control : set)
            levels[control] = { *mixer.get(control), 0.0 };

    const double from = levels.at(id).reference;
    if (from == 0.0)
        return changes;
    for (auto &[control, kept] : levels)
        kept.last = control == id ? value : limited(control.kind, kept.reference * (value / from));
    for (const ParamId &target : targets)
        changes.push_back({ target, levels.at(target).last });
    memories_[set] = std::move(levels);
    return changes;
}

} // namespace hdsp
