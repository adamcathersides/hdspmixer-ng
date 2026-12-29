// SPDX-License-Identifier: GPL-2.0-or-later
// The settings for remote control over OSC, and how it goes.
#pragma once

#include "client/network_model.h"

#include <QString>
#include <QStringList>
#include <QVariantList>

namespace hdsp {

class OscModel : public NetworkModel {
    Q_OBJECT
    Q_PROPERTY(bool anyDevice READ anyDevice WRITE setAnyDevice NOTIFY changed)
    Q_PROPERTY(QString pickup READ pickup WRITE setPickup NOTIFY changed) // untold, always, never
    Q_PROPERTY(bool heard READ heard NOTIFY changed) // something has arrived
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged) // address, feedbackPort
    Q_PROPERTY(QStringList strangers READ strangers NOTIFY strangersChanged)
public:
    using NetworkModel::NetworkModel;

    bool anyDevice() const { return event_.settings.anyDevice; }
    QString pickup() const;
    bool heard() const { return event_.heard; }
    QVariantList devices() const { return devices_; }
    QStringList strangers() const { return strangers_; }

    void refresh() override;
    void setAnyDevice(bool);
    void setPickup(const QString &);
    Q_INVOKABLE void allow(const QString &address);
    Q_INVOKABLE void remove(const QString &address);
    Q_INVOKABLE void setFeedbackPort(const QString &address, int port); // 0 for none

    void set(const OscEvent &); // for MixerClient

signals:
    void devicesChanged();
    void strangersChanged();

private:
    const NetworkEvent &event() const override { return event_; }
    const NetworkSettings &network() const override { return event_.settings; }
    void changeNetwork(const NetworkSettings &) override;
    void change(const OscSettings &);

    OscEvent event_;
    QVariantList devices_;
    QStringList strangers_;
};

} // namespace hdsp
