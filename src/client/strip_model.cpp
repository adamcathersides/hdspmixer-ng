// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/strip_model.h"

#include "core/gain.h"

#include <utility>

namespace hdsp {
namespace {

constexpr quint32 bit(StripModel::Role role)
{
    return 1u << (role - StripModel::NameRole);
}

} // namespace

StripModel::StripModel(Row row, QObject *parent)
    : QAbstractListModel(parent), row_(row)
{
}

int StripModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(strips_.size());
}

QVariant StripModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const Strip &strip = strips_[size_t(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return strip.name;
    case OriginalNameRole: return strip.originalName;
    case PathRole: return strip.path;
    case LevelRole: return strip.level;
    case PosRole: return strip.pos;
    case DbRole: return strip.db;
    case PanRole: return strip.pan;
    case MutedRole: return strip.muted;
    case SoloedRole: return strip.soloed;
    case LinkedRole: return strip.linked;
    case AudibleRole: return strip.audible;
    case MeterIndexRole: return strip.meterIndex;
    case PartnerRowRole: return strip.partnerRow;
    }
    return {};
}

QHash<int, QByteArray> StripModel::roleNames() const
{
    return { { NameRole, "name" },       { OriginalNameRole, "originalName" },
             { PathRole, "path" },       { LevelRole, "level" },
             { PosRole, "pos" },         { DbRole, "db" },
             { PanRole, "pan" },         { MutedRole, "muted" },
             { SoloedRole, "soloed" },   { LinkedRole, "linked" },
             { AudibleRole, "audible" }, { MeterIndexRole, "meterIndex" },
             { PartnerRowRole, "partnerRow" } };
}

QString StripModel::name(int ch) const
{
    return ch >= 0 && ch < rowCount() ? strips_[size_t(ch)].name : QString();
}

QString StripModel::originalName(int ch) const
{
    return ch >= 0 && ch < rowCount() ? strips_[size_t(ch)].originalName : QString();
}

void StripModel::reset(const Mixer &mixer, int pair, const std::vector<QString> &names)
{
    const Layout &layout = mixer.layout();
    const std::vector<Channel> &channels = row_ == Row::Input ? layout.inputs
        : row_ == Row::Playback                               ? layout.playbacks
                                                              : layout.outputs;
    size_t meterOffset = 0;
    if (row_ != Row::Input)
        meterOffset += layout.inputs.size();
    if (row_ == Row::Output)
        meterOffset += layout.playbacks.size();

    const int before = count();
    beginResetModel();
    strips_.clear();
    for (size_t i = 0; i < channels.size(); ++i) {
        const int ch = int(i);
        const ParamId link{ Kind::Link, row_, ch };
        Strip strip;
        strip.name = names[i];
        strip.originalName = QString::fromStdString(channels[i].name);
        strip.path = QString::fromStdString(toPath(link)).chopped(qsizetype(sizeof "/link") - 1);
        strip.meterIndex = int(meterOffset + i);
        strip.partnerRow = mixer.get(link) ? ch ^ 1 : -1;
        strip.db = levelToDb(strip.level); // like level and pos, before any update
        update(strip, ch, mixer, pair);
        strips_.push_back(std::move(strip));
    }
    endResetModel();
    if (count() != before)
        emit countChanged();
}

void StripModel::setName(int ch, const QString &name)
{
    if (ch < 0 || ch >= rowCount() || strips_[size_t(ch)].name == name)
        return;
    strips_[size_t(ch)].name = name;
    report(ch, ch, bit(NameRole));
}

void StripModel::refresh(const Mixer &mixer, int pair, Report how)
{
    std::vector<Roles> changed(strips_.size());
    for (size_t i = 0; i < strips_.size(); ++i)
        changed[i] = update(strips_[i], int(i), mixer, pair);

    // Only now, so that whoever is told sees every strip up to date.
    int first = -1, last = -1;
    Roles roles = 0;
    for (int i = 0; i < int(changed.size()); ++i) {
        const Roles now = changed[size_t(i)];
        if (how == Report::Exact && roles && now != roles) {
            report(first, last, roles);
            roles = 0;
        }
        if (!now)
            continue;
        if (!roles)
            first = i;
        last = i;
        roles |= now;
    }
    if (roles)
        report(first, last, roles);
}

StripModel::Roles StripModel::update(Strip &strip, int ch, const Mixer &mixer, int pair) const
{
    Roles changed = 0;
    const auto assign = [&](auto &field, auto value, Role role) {
        if (field == value)
            return false;
        field = value;
        changed |= bit(role);
        return true;
    };
    const auto get = [&](Kind kind, int pair = 0) {
        return mixer.get({ kind, row_, ch, pair }).value_or(0.0);
    };

    const bool output = row_ == Row::Output;
    const double level = output ? get(Kind::OutputLevel) : get(Kind::SendLevel, pair);
    if (assign(strip.level, level, LevelRole)) {
        assign(strip.pos, output ? outputToPos(level) : levelToPos(level), PosRole);
        assign(strip.db, levelToDb(level), DbRole);
    }
    if (!output) {
        assign(strip.pan, get(Kind::SendPan, pair), PanRole);
        assign(strip.muted, get(Kind::Mute) != 0.0, MutedRole);
        assign(strip.soloed, get(Kind::Solo) != 0.0, SoloedRole);
        assign(strip.audible, mixer.audible(row_, ch), AudibleRole);
    }
    assign(strip.linked, get(Kind::Link) != 0.0, LinkedRole);
    return changed;
}

void StripModel::report(int first, int last, Roles roles)
{
    QList<int> list;
    for (int role = NameRole; role <= PartnerRowRole; ++role)
        if (roles & bit(Role(role)))
            list.append(role);
    emit dataChanged(index(first), index(last), list);
}

} // namespace hdsp
