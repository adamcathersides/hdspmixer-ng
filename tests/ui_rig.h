// SPDX-License-Identifier: GPL-2.0-or-later
// The real service on a simulated card, in this process, with a client on it.
#pragma once

#include "app/qml_types.h"
#include "card/sim_card.h"
#include "client/mixer_client.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QObject>
#include <QTemporaryDir>

#include <memory>

namespace hdsp {

class UiRig : public QObject {
    Q_OBJECT
public:
    UiRig() : client_(dir_.filePath(QStringLiteral("ui.sock"))) { MixerForeign::instance = &client_; }

    MixerClient &client() { return client_; }
    SimCard &card() { return *card_; }

    // With a new card and nothing saved. The client connects by itself.
    Q_INVOKABLE void start()
    {
        stop();
        const QString config = dir_.filePath(QStringLiteral("config%1").arg(++starts_));
        card_ = std::make_unique<SimCard>();
        store_ = std::make_unique<Store>(config);
        engine_ = std::make_unique<Engine>(*card_, *store_, [] { return false; });
        engine_->start();
        server_ = std::make_unique<Server>();
        server_->setEngine(*engine_, *card_);
        listen();
    }
    // Without a card.
    Q_INVOKABLE void startWithout(const QString &reason)
    {
        stop();
        server_ = std::make_unique<Server>();
        server_->setNoCardReason(reason);
        listen();
    }
    Q_INVOKABLE void stop()
    {
        server_.reset();
        engine_.reset();
        store_.reset();
        card_.reset();
    }

    // What the service has, or -1.
    Q_INVOKABLE double value(const QString &path) const
    {
        const auto id = fromPath(path.toStdString());
        return id && engine_ ? engine_->mixer().get(*id).value_or(-1) : -1;
    }
    // As another program would.
    Q_INVOKABLE void set(const QString &path, double value)
    {
        if (const auto id = fromPath(path.toStdString()))
            engine_->set(*id, value, 0);
    }
    Q_INVOKABLE void setDoubleSpeed(bool on) { card_->setSpeed(on ? Speed::Double : Speed::Single); }
    Q_INVOKABLE void setPresent(bool present) { card_->setPresent(present); }

private:
    void listen()
    {
        QString error;
        if (!server_->listen(dir_.filePath(QStringLiteral("ui.sock")), &error))
            qFatal("%s", qPrintable(error));
    }

    QTemporaryDir dir_;
    int starts_ = 0;
    std::unique_ptr<SimCard> card_;
    std::unique_ptr<Store> store_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<Server> server_;
    MixerClient client_;
};

} // namespace hdsp
