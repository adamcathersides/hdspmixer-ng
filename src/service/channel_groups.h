// SPDX-License-Identifier: GPL-2.0-or-later
// The groups as they are kept in the file: by channel id, for all speeds.
#pragma once

#include "core/groups.h"
#include "core/layout.h"

#include <QJsonObject>
#include <QString>

#include <array>
#include <set>

namespace hdsp {

// "<row>/<channel id>": names a channel in anything that outlives a layout.
QString channelKey(Row, const Channel &);

class ChannelGroups {
public:
    // {"fader":[["input/adat1.1"],[],[],[]],"mute":[...],"solo":[...]}
    void load(const QJsonObject &);
    QJsonObject toJson() const; // empty if there are no members

    bool set(GroupKind, int group, const QString &channelKey, bool member); // true if it changed
    // Without the channels that the layout lacks.
    Groups in(const Layout &) const;

private:
    std::array<std::array<std::set<QString>, kGroups>, 3> members_; // by GroupKind, number
};

} // namespace hdsp
