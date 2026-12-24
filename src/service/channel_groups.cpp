// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/channel_groups.h"

#include <QJsonArray>

namespace hdsp {
namespace {

constexpr const char *kKinds[] = { "fader", "mute", "solo" }; // by GroupKind

} // namespace

QString channelKey(Row row, const Channel &channel)
{
    const QLatin1String rowName(row == Row::Input      ? "input"
                                : row == Row::Playback ? "playback"
                                                       : "output");
    return rowName + QLatin1Char('/') + QString::fromStdString(channel.id);
}

void ChannelGroups::load(const QJsonObject &json)
{
    for (size_t kind = 0; kind < members_.size(); ++kind) {
        const QJsonArray groups = json[QLatin1String(kKinds[kind])].toArray();
        for (int number = 0; number < kGroups; ++number) {
            const QJsonArray keys = groups.at(number).toArray();
            for (const QJsonValue &key : keys)
                members_[kind][size_t(number)].insert(key.toString());
        }
    }
}

QJsonObject ChannelGroups::toJson() const
{
    QJsonObject json;
    bool any = false;
    for (size_t kind = 0; kind < members_.size(); ++kind) {
        QJsonArray groups;
        for (const std::set<QString> &group : members_[kind]) {
            QJsonArray keys;
            for (const QString &key : group)
                keys.append(key);
            any |= !group.empty();
            groups.append(keys);
        }
        json[QLatin1String(kKinds[kind])] = groups;
    }
    return any ? json : QJsonObject();
}

bool ChannelGroups::set(GroupKind kind, int group, const QString &channelKey, bool member)
{
    std::set<QString> &keys = members_[size_t(kind)][size_t(group)];
    return member ? keys.insert(channelKey).second : keys.erase(channelKey) > 0;
}

Groups ChannelGroups::in(const Layout &layout) const
{
    Groups groups;
    const auto add = [&](Row row, const std::vector<Channel> &channels) {
        for (size_t ch = 0; ch < channels.size(); ++ch) {
            const QString key = channelKey(row, channels[ch]);
            for (size_t kind = 0; kind < members_.size(); ++kind)
                for (size_t number = 0; number < kGroups; ++number)
                    if (members_[kind][number].contains(key))
                        groups.members[kind][number].insert({ row, int(ch) });
        }
    };
    add(Row::Input, layout.inputs);
    add(Row::Playback, layout.playbacks);
    add(Row::Output, layout.outputs);
    return groups;
}

} // namespace hdsp
