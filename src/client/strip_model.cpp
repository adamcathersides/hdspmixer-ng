// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/strip_model.h"

#include "core/gain.h"
#include "ipc/messages.h"

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr quint32 bit(StripModel::Role role)
{
    return 1u << (role - StripModel::NameRole);
}

QString usedAs(const Roles &roles, Row row, int ch)
{
    if (row == Row::Input && ch == roles.talkInput)
        return QStringLiteral("talk");
    if (row != Row::Output)
        return {};
    const int pair = ch / 2;
    if (pair == roles.main)
        return roleName(Role::Main);
    if (pair == roles.speakerB)
        return roleName(Role::SpeakerB);
    for (size_t i = 0; i < roles.phones.size(); ++i)
        if (pair == roles.phones[i])
            return roleName(Role(size_t(Role::Phones1) + i));
    return {};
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
    case UsedAsRole: return strip.usedAs;
    case FaderGroupsRole: return strip.groups[size_t(GroupKind::Fader)];
    case MuteGroupsRole: return strip.groups[size_t(GroupKind::Mute)];
    case SoloGroupsRole: return strip.groups[size_t(GroupKind::Solo)];
    case RoutedToRole: return QVariant::fromValue(strip.routedTo);
    case PairRole: return strip.pair;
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
             { PartnerRowRole, "partnerRow" },
             { UsedAsRole, "role" },
             { FaderGroupsRole, "faderGroups" },
             { MuteGroupsRole, "muteGroups" },
             { SoloGroupsRole, "soloGroups" },
             { RoutedToRole, "routedTo" },
             { PairRole, "pair" } };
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

void StripModel::setHiddenPairs(const QList<int> &pairs)
{
    if (std::exchange(hiddenPairs_, pairs) != pairs)
        emit hiddenPairsChanged();
    updateHiddenSoloed();
}

void StripModel::updateHiddenSoloed()
{
    const bool soloed = std::any_of(hiddenPairs_.begin(), hiddenPairs_.end(), [&](int pair) {
        const auto on = [&](int ch) { return ch < count() && strips_[size_t(ch)].soloed; };
        return on(2 * pair) || on(2 * pair + 1);
    });
    if (std::exchange(hiddenSoloed_, soloed) != soloed)
        emit hiddenSoloedChanged();
}

void StripModel::setGroups(const Groups &groups)
{
    std::vector<Roles> changed(strips_.size());
    for (size_t i = 0; i < strips_.size(); ++i)
        for (GroupKind kind : { GroupKind::Fader, GroupKind::Mute, GroupKind::Solo }) {
            int mask = 0;
            for (int group = 0; group < kGroups; ++group)
                if (groups.members[size_t(kind)][size_t(group)].contains({ row_, int(i) }))
                    mask |= 1 << group;
            if (std::exchange(strips_[i].groups[size_t(kind)], mask) != mask)
                changed[i] |= bit(Role(FaderGroupsRole + int(kind)));
        }
    report(changed, Report::Exact);
}

void StripModel::refresh(const Mixer &mixer, int pair, Report how)
{
    std::vector<Roles> changed(strips_.size());
    for (size_t i = 0; i < strips_.size(); ++i)
        changed[i] = update(strips_[i], int(i), mixer, pair);
    report(changed, how);
    updateHiddenSoloed();
}

// To be called once all strips are up to date, for whoever is told looks at them.
void StripModel::report(const std::vector<Roles> &changed, Report how)
{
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
    if (output)
        pair = ch / 2;
    else if (size_t(ch) < pairs_.size())
        pair = pairs_[size_t(ch)];
    assign(strip.pair, pair, PairRole);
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
        QList<int> others;
        const hdsp::Roles &uses = mixer.roles();
        for (int other = 0; level == 0.0 && other < int(mixer.layout().pairs.size()); ++other)
            if (get(Kind::SendLevel, other) > 0.0 && !(uses.main >= 0 && other == uses.speakerB))
                others.append(other);
        assign(strip.routedTo, others, RoutedToRole);
    }
    assign(strip.linked, get(Kind::Link) != 0.0, LinkedRole);
    assign(strip.usedAs, usedAs(mixer.roles(), row_, ch), UsedAsRole);
    return changed;
}

void StripModel::report(int first, int last, Roles roles)
{
    QList<int> list;
    for (int role = NameRole; role <= LastRole; ++role)
        if (roles & bit(Role(role)))
            list.append(role);
    emit dataChanged(index(first), index(last), list);
}

} // namespace hdsp
