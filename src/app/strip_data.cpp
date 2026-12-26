// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/strip_data.h"

namespace hdsp {

void StripData::setModel(StripModel *model)
{
    if (model == model_)
        return;
    if (model_)
        model_->disconnect(this);
    model_ = model;
    if (model) {
        connect(model, &QAbstractItemModel::dataChanged, this, &StripData::onDataChanged);
        connect(model, &QAbstractItemModel::modelReset, this, &StripData::reportAll);
    }
    emit modelChanged();
    reportAll();
}

void StripData::setChannel(int channel)
{
    if (channel == channel_)
        return;
    channel_ = channel;
    emit channelChanged();
    reportAll();
}

QVariant StripData::get(StripModel::Role role) const
{
    return valid() ? model_->data(model_->index(channel_), role) : QVariant();
}

void StripData::onDataChanged(const QModelIndex &first, const QModelIndex &last,
                              const QList<int> &roles)
{
    if (channel_ < first.row() || channel_ > last.row())
        return;
    for (int role : roles)
        report(role);
}

void StripData::report(int role)
{
    switch (role) {
    case StripModel::NameRole: emit nameChanged(); break;
    case StripModel::LevelRole: emit levelChanged(); break;
    case StripModel::PosRole: emit positionChanged(); break;
    case StripModel::PanRole: emit panChanged(); break;
    case StripModel::MutedRole: emit mutedChanged(); break;
    case StripModel::SoloedRole: emit soloedChanged(); break;
    case StripModel::LinkedRole: emit linkedChanged(); break;
    case StripModel::AudibleRole: emit audibleChanged(); break;
    case StripModel::UsedAsRole: emit roleChanged(); break;
    case StripModel::FaderGroupsRole: emit faderGroupsChanged(); break;
    case StripModel::MuteGroupsRole: emit muteGroupsChanged(); break;
    case StripModel::SoloGroupsRole: emit soloGroupsChanged(); break;
    case StripModel::RoutedToRole: emit routedToChanged(); break;
    case StripModel::PairRole: emit pairChanged(); break;
    }
}

void StripData::reportAll()
{
    emit identityChanged();
    for (int role = StripModel::NameRole; role <= StripModel::LastRole; ++role)
        report(role);
}

} // namespace hdsp
