// SPDX-License-Identifier: GPL-2.0-or-later
// The real service on a simulated card, in this process, with a client on it.
#pragma once

#include "app/qml_types.h"
#include "card/sim_card.h"
#include "client/mixer_client.h"
#include "madi_card.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QObject>
#include <QTemporaryDir>
#include <QWindow>

#include <memory>

namespace hdsp {

class UiRig : public QObject {
    Q_OBJECT
public:
    UiRig() : client_(dir_.filePath(QStringLiteral("ui.sock"))) { MixerForeign::instance = &client_; }

    MixerClient &client() { return client_; }
    CardBackend &card() { return *card_; }

    // With a new card and nothing saved. The client connects by itself.
    Q_INVOKABLE void start()
    {
        auto sim = std::make_unique<SimCard>();
        SimCard *const card = sim.get();
        startWith(std::move(sim));
        sim_ = card;
    }
    Q_INVOKABLE void startMadi() { startWith(std::make_unique<MadiCard>()); }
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
        sim_ = nullptr;
        card_.reset();
    }

    // What the service has, or -1.
    Q_INVOKABLE double value(const QString &path) const
    {
        const auto id = fromPath(path.toStdString());
        return id && engine_ ? engine_->mixer().get(*id).value_or(-1) : -1;
    }
    // What the client shows, or -1.
    Q_INVOKABLE double shown(const QString &path) const
    {
        const auto id = fromPath(path.toStdString());
        return id ? client_.mixer().get(*id).value_or(-1) : -1;
    }
    // A key that is held down, for the second time and so on.
    Q_INVOKABLE void repeatKey(int key, const QString &text)
    {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text, true);
        QCoreApplication::sendEvent(QGuiApplication::focusWindow(), &event);
    }
    // As another program would.
    Q_INVOKABLE void set(const QString &path, double value)
    {
        if (const auto id = fromPath(path.toStdString()))
            engine_->set(*id, value, 0);
    }
    Q_INVOKABLE void setDoubleSpeed(bool on) { sim_->setSpeed(on ? Speed::Double : Speed::Single); }
    Q_INVOKABLE void setPresent(bool present) { sim_->setPresent(present); }

private:
    void startWith(std::unique_ptr<CardBackend> card)
    {
        stop();
        const QString config = dir_.filePath(QStringLiteral("config%1").arg(++starts_));
        card_ = std::move(card);
        store_ = std::make_unique<Store>(config);
        engine_ = std::make_unique<Engine>(*card_, *store_, [] { return false; });
        engine_->start();
        server_ = std::make_unique<Server>();
        server_->setEngine(*engine_, *card_);
        listen();
    }
    void listen()
    {
        QString error;
        if (!server_->listen(dir_.filePath(QStringLiteral("ui.sock")), &error))
            qFatal("%s", qPrintable(error));
    }

    QTemporaryDir dir_;
    int starts_ = 0;
    std::unique_ptr<CardBackend> card_;
    SimCard *sim_ = nullptr; // the card, if it is that kind
    std::unique_ptr<Store> store_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<Server> server_;
    MixerClient client_;
};

} // namespace hdsp
