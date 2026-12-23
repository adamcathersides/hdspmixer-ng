// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/control_key.h"

#include <QStringList>

#include <vector>

namespace hdsp {
namespace {

const std::vector<Channel> &channelsOf(const Layout &layout, Row row)
{
    return row == Row::Input ? layout.inputs : row == Row::Playback ? layout.playbacks : layout.outputs;
}

const std::vector<Channel> *channelsOf(const Layout &layout, const QString &row)
{
    if (row == QLatin1String("input"))
        return &layout.inputs;
    if (row == QLatin1String("playback"))
        return &layout.playbacks;
    return row == QLatin1String("output") ? &layout.outputs : nullptr;
}

// -1 if there is none.
int indexOf(const std::vector<Channel> &channels, const QString &id)
{
    for (size_t ch = 0; ch < channels.size(); ++ch)
        if (id == QString::fromStdString(channels[ch].id))
            return int(ch);
    return -1;
}

} // namespace

QString controlKey(const Layout &layout, const Target &target)
{
    const QString path = QString::fromStdString(toPath(target));
    const ParamId *id = std::get_if<ParamId>(&target);
    if (path.isEmpty() || !id || !isStripControl(id->kind))
        return path;

    // "", row, number, then for a send "send" and the pair's number, and what it is
    QStringList parts = path.split(QLatin1Char('/'));
    const std::vector<Channel> &channels = channelsOf(layout, id->row);
    size_t ch = size_t(id->ch);
    if (id->kind == Kind::Link) {
        ch &= ~size_t(1);
        if (ch + 1 >= channels.size())
            return {};
    }
    if (ch >= channels.size())
        return {};
    parts[2] = QString::fromStdString(channels[ch].id);
    if (id->kind == Kind::SendLevel || id->kind == Kind::SendPan) {
        if (size_t(id->pair) >= layout.pairs.size())
            return {};
        parts[4] = QString::fromStdString(layout.outputs[size_t(2 * id->pair)].id);
    }
    return parts.join(QLatin1Char('/'));
}

std::optional<Target> controlFor(const Layout &layout, const QString &key)
{
    QStringList parts = key.split(QLatin1Char('/'));
    if (parts.size() > 3) {
        if (const std::vector<Channel> *channels = channelsOf(layout, parts[1]))
            parts[2] = QString::number(indexOf(*channels, parts[2]) + 1); // 0 is in no path
        if (parts.size() > 5)
            parts[4] = QString::number(indexOf(layout.outputs, parts[4]) / 2 + 1);
    }
    const std::optional<Target> target = targetFromPath(parts.join(QLatin1Char('/')).toStdString());
    // It has another key if the pair was unknown or its right channel, or the link's
    // second strip.
    return target && controlKey(layout, *target) == key ? target : std::nullopt;
}

} // namespace hdsp
