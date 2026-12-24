// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/groups.h"

#include "core/gain.h"

#include <cmath>

namespace hdsp {
namespace {

// Fader travels this close are the same: above the rounding of the curves, far
// below one step of the card.
constexpr double kNoTravel = 1e-9;

double position(Kind kind, double level)
{
    return kind == Kind::OutputLevel ? outputToPos(level) : levelToPos(level);
}

double atPosition(Kind kind, double position)
{
    return kind == Kind::OutputLevel ? posToOutput(position) : posToLevel(position);
}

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

// The name a balance is kept under. Both sides of a linked pair have the same
// level, so the pair goes by its first strip.
ParamId kept(const Mixer &mixer, ParamId id)
{
    if (mixer.get({ Kind::Link, id.row, id.ch }) == 1.0)
        id.ch &= ~1;
    return id;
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
            for (const auto &[control, level] : memory.second)
                if (mixer.get(control) != level.last)
                    return true;
            return false;
        });

    // The value it has already is no move.
    if (level && mixer.get(id) == value)
        return changes;

    const std::vector<ParamId> targets = members(mixer, groups, id);
    if (!level) {
        for (const ParamId &target : targets)
            changes.push_back({ target, value });
        return changes;
    }
    if (targets.empty())
        return changes;

    const ParamId moved = kept(mixer, id);
    std::set<ParamId> set{ moved };
    for (const ParamId &target : targets)
        set.insert(kept(mixer, target));
    // One that was held back is not where the balance says: moving it starts afresh.
    std::map<ParamId, Level> levels;
    if (const auto it = memories_.find(set); it != memories_.end() && !it->second.at(moved).held)
        levels = it->second;
    else
        for (const ParamId &control : set)
            levels[control] = { *mixer.get(control) };

    Level &mine = levels.at(moved);
    mine.byUser = true;
    const double travel = position(moved.kind, value) - position(moved.kind, mine.reference);
    const bool back = std::abs(travel) < kNoTravel;
    for (auto &[control, level] : levels) {
        if (control == moved) {
            level.last = value;
            level.held = false;
            continue;
        }
        // A group does not open a channel that was off by itself.
        const bool off = level.reference == 0.0 && !level.byUser;
        const double to = position(control.kind, level.reference) + travel;
        level.held = !back && (off || to < -kNoTravel || to > 1.0 + kNoTravel);
        // Off and top are exact: the curves clamp.
        level.last = back || off ? level.reference : atPosition(control.kind, to);
    }
    for (const ParamId &target : targets)
        changes.push_back({ target, levels.at(kept(mixer, target)).last });
    memories_[set] = std::move(levels);
    return changes;
}

} // namespace hdsp
