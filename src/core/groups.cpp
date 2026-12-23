// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/groups.h"

namespace hdsp {

std::vector<Change> followers(const Mixer &mixer, const Groups &groups, const ParamId &id,
                              double value, const std::function<double(const ParamId &)> &base)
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

    const bool level = kind == GroupKind::Fader;
    const double from = level ? base(id) : 0.0;
    if (level && from == 0.0)
        return {};

    std::vector<Change> changes;
    for (const Strip &strip : others) {
        ParamId target = id;
        target.row = strip.row;
        target.ch = strip.ch;
        // Sends move sends and outputs move outputs; outputs have no mute or solo.
        if (mixer.get(target))
            changes.push_back({ target, level ? base(target) * (value / from) : value });
    }
    return changes;
}

} // namespace hdsp
