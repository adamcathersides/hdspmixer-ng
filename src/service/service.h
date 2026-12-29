// SPDX-License-Identifier: GPL-2.0-or-later
// The whole service: opens the card, waiting for one if need be, and serves it.
#pragma once

#include "card/backend.h"
#include "midi/ports.h"
#include "service/card_settings.h"
#include "service/engine.h"
#include "service/mapping_file.h"
#include "service/midi_control.h"
#include "service/osc_service.h"
#include "service/server.h"
#include "service/store.h"
#include "service/web_service.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

namespace hdsp {

class Service : public QObject {
    Q_OBJECT
public:
    // Returns null with the reason in error if there is no card to use.
    using CardOpener = std::function<std::unique_ptr<CardBackend>(QString *error)>;

    // Without ports MIDI is switched off.
    Service(CardOpener, const QString &configDir,
            std::function<bool()> otherMixerRunning = [] { return stockMixerRunning(); },
            int retryMs = 2000, std::unique_ptr<MidiPorts> = nullptr,
            NetworkChoices = networkChoices, WebTimes = {});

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
    void startMidi();
    QString pathBesideMix(const char *what) const;

    const CardOpener opener_;
    const std::function<bool()> otherMixerRunning_;
    QTimer retryTimer_;
    QString reason_;
    // Each needs those before it.
    Store store_;
    std::unique_ptr<CardBackend> card_;
    std::unique_ptr<CardSettings> cardSettings_;
    std::unique_ptr<Engine> engine_;
    const std::unique_ptr<MidiPorts> ports_;
    std::optional<MappingFile> mappings_;
    std::unique_ptr<MidiControl> midi_;
    OscService osc_;
    WebService web_;
    Server server_;
};

} // namespace hdsp
