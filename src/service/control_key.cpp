// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/control_key.h"

#include <QStringList>

#include <vector>

namespace hdsp {
namespace {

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
    const std::vector<Channel> &channels = layout.channels(id->row);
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
        if (const std::optional<Row> row = parseRow(parts[1].toStdString()))
            parts[2] = QString::number(indexOf(layout.channels(*row), parts[2]) + 1); // 0 is in no path
        if (parts.size() > 5)
            parts[4] = QString::number(indexOf(layout.outputs, parts[4]) / 2 + 1);
    }
    const std::optional<Target> target = targetFromPath(parts.join(QLatin1Char('/')).toStdString());
    // It has another key if the pair was unknown or its right channel, or the link's
    // second strip.
    return target && controlKey(layout, *target) == key ? target : std::nullopt;
}

} // namespace hdsp
