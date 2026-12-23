// SPDX-License-Identifier: GPL-2.0-or-later
// The whole service: opens the card, waiting for one if need be, and serves it.
#pragma once

#include "card/backend.h"
#include "service/engine.h"
#include "service/osc_service.h"
#include "service/server.h"
#include "service/store.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

namespace hdsp {

class Service : public QObject {
    Q_OBJECT
public:
    // Returns null with the reason in error if there is no card to use.
    using CardOpener = std::function<std::unique_ptr<CardBackend>(QString *error)>;

    Service(CardOpener, const QString &configDir,
            std::function<bool()> otherMixerRunning = [] { return stockMixerRunning(); },
            int retryMs = 2000);

    // See Server::listen. Works before a card is there.
    bool listen(const QString &path, QString *error);
    // Opens the card, or keeps trying.
    void start();
    // See Engine::savePending. True if there is no card yet.
    bool savePending();

signals:
    void cardOpened(const QString &name);
    void noCard(const QString &reason); // only when the reason changes

private:
    void openCard();

    const CardOpener opener_;
    const std::function<bool()> otherMixerRunning_;
    QTimer retryTimer_;
    QString reason_;
    // Each needs those before it.
    Store store_;
    std::unique_ptr<CardBackend> card_;
    std::unique_ptr<Engine> engine_;
    OscService osc_;
    Server server_;
};

} // namespace hdsp
