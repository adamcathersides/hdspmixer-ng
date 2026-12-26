// SPDX-License-Identifier: GPL-2.0-or-later
// One strip of a StripModel as an object to bind to. A delegate can thus show
// two strips, and a change reaches only the bindings of what changed.
#pragma once

#include "client/strip_model.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

class StripData : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(hdsp::StripModel *model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(int channel READ channel WRITE setChannel NOTIFY channelChanged)
    // Whether the model has this channel. If not, the rest is empty or 0.
    Q_PROPERTY(bool valid READ valid NOTIFY identityChanged)
    Q_PROPERTY(QString path READ path NOTIFY identityChanged)
    Q_PROPERTY(QString originalName READ originalName NOTIFY identityChanged)
    Q_PROPERTY(int meterIndex READ meterIndex NOTIFY identityChanged)
    Q_PROPERTY(bool linkable READ linkable NOTIFY identityChanged)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double pan READ pan NOTIFY panChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY mutedChanged)
    Q_PROPERTY(bool soloed READ soloed NOTIFY soloedChanged)
    Q_PROPERTY(bool linked READ linked NOTIFY linkedChanged)
    Q_PROPERTY(bool audible READ audible NOTIFY audibleChanged)
    Q_PROPERTY(QString role READ role NOTIFY roleChanged) // see StripModel::UsedAsRole
    // Bit 0 for the first group of that kind
    Q_PROPERTY(int faderGroups READ faderGroups NOTIFY faderGroupsChanged)
    Q_PROPERTY(int muteGroups READ muteGroups NOTIFY muteGroupsChanged)
    Q_PROPERTY(int soloGroups READ soloGroups NOTIFY soloGroupsChanged)
    Q_PROPERTY(QList<int> routedTo READ routedTo NOTIFY routedToChanged) // see StripModel
    Q_PROPERTY(int pair READ pair NOTIFY pairChanged) // the output pair of its level and pan
public:
    using QObject::QObject;

    StripModel *model() const { return model_; }
    void setModel(StripModel *);
    int channel() const { return channel_; }
    void setChannel(int);

    bool valid() const { return model_ && channel_ >= 0 && channel_ < model_->count(); }
    QString path() const { return get(StripModel::PathRole).toString(); }
    QString originalName() const { return get(StripModel::OriginalNameRole).toString(); }
    int meterIndex() const { return valid() ? get(StripModel::MeterIndexRole).toInt() : -1; }
    bool linkable() const { return valid() && get(StripModel::PartnerRowRole).toInt() >= 0; }
    QString name() const { return get(StripModel::NameRole).toString(); }
    double level() const { return get(StripModel::LevelRole).toDouble(); }
    double position() const { return get(StripModel::PosRole).toDouble(); }
    double pan() const { return get(StripModel::PanRole).toDouble(); }
    bool muted() const { return get(StripModel::MutedRole).toBool(); }
    bool soloed() const { return get(StripModel::SoloedRole).toBool(); }
    bool linked() const { return get(StripModel::LinkedRole).toBool(); }
    bool audible() const { return get(StripModel::AudibleRole).toBool(); }
    QString role() const { return get(StripModel::UsedAsRole).toString(); }
    int faderGroups() const { return get(StripModel::FaderGroupsRole).toInt(); }
    int muteGroups() const { return get(StripModel::MuteGroupsRole).toInt(); }
    int soloGroups() const { return get(StripModel::SoloGroupsRole).toInt(); }
    QList<int> routedTo() const { return get(StripModel::RoutedToRole).value<QList<int>>(); }
    int pair() const { return get(StripModel::PairRole).toInt(); }

signals:
    void modelChanged();
    void channelChanged();
    // It is another strip now. Everything else is reported as changed as well.
    void identityChanged();
    void nameChanged();
    void levelChanged();
    void positionChanged();
    void panChanged();
    void mutedChanged();
    void soloedChanged();
    void linkedChanged();
    void audibleChanged();
    void roleChanged();
    void faderGroupsChanged();
    void muteGroupsChanged();
    void soloGroupsChanged();
    void routedToChanged();
    void pairChanged();

private:
    QVariant get(StripModel::Role) const;
    void onDataChanged(const QModelIndex &first, const QModelIndex &last, const QList<int> &roles);
    void report(int role);
    void reportAll();

    QPointer<StripModel> model_;
    int channel_ = -1;
};

} // namespace hdsp
