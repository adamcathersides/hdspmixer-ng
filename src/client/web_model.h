// SPDX-License-Identifier: GPL-2.0-or-later
// The settings for the web interface, and the browsers that use it or want to.
#pragma once

#include "client/network_model.h"

#include <QString>
#include <QVariantList>

namespace hdsp {

class WebModel : public NetworkModel {
    Q_OBJECT
    Q_PROPERTY(QString url READ url NOTIFY changed) // for the browser, or empty
    Q_PROPERTY(QVariantList browsers READ browsers NOTIFY browsersChanged) // id, name, present
    Q_PROPERTY(QVariantList waiting READ waiting NOTIFY waitingChanged) // id, name, code
public:
    using NetworkModel::NetworkModel;

    QString url() const { return event_.at.isEmpty() ? QString() : QStringLiteral("http://") + event_.at; }
    QVariantList browsers() const { return browsers_; }
    QVariantList waiting() const { return waiting_; }

    void refresh() override;
    Q_INVOKABLE void allow(int id);
    Q_INVOKABLE void remove(int id);

    void set(const WebEvent &); // for MixerClient

signals:
    void browsersChanged();
    void waitingChanged();

private:
    const NetworkEvent &event() const override { return event_; }
    const NetworkSettings &network() const override { return event_.settings; }
    void changeNetwork(const NetworkSettings &) override;

    WebEvent event_;
    QVariantList browsers_, waiting_;
};

} // namespace hdsp
