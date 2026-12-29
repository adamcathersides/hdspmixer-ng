// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/service.h"

#include <utility>

namespace hdsp {

Service::Service(CardOpener opener, const QString &configDir,
                 std::function<bool()> otherMixerRunning, int retryMs,
                 std::unique_ptr<MidiPorts> ports, NetworkChoices choices, WebTimes webTimes)
    : opener_(std::move(opener)), otherMixerRunning_(std::move(otherMixerRunning)),
      store_(configDir), ports_(std::move(ports)), osc_(configDir, choices),
      web_(configDir, choices, webTimes)
{
    server_.setOsc(osc_);
    server_.setWeb(web_);
    retryTimer_.setSingleShot(true);
    retryTimer_.setInterval(retryMs);
    connect(&retryTimer_, &QTimer::timeout, this, &Service::openCard);
}

bool Service::listen(const QString &path, QString *error)
{
    if (!server_.listen(path, error))
        return false;
    web_.start(path);
    return true;
}

void Service::start()
{
    openCard();
}

bool Service::savePending()
{
    return !engine_ || engine_->savePending();
}

void Service::openCard()
{
    QString reason;
    card_ = opener_(&reason);
    if (!card_) {
        retryTimer_.start();
        if (reason != reason_) {
            reason_ = reason;
            server_.setNoCardReason(reason);
            emit noCard(reason);
        }
        return;
    }
    cardSettings_ = std::make_unique<CardSettings>(*card_, pathBesideMix("card"));
    cardSettings_->restore();
    server_.setCardSettings(*cardSettings_);
    engine_ = std::make_unique<Engine>(*card_, store_, otherMixerRunning_);
    engine_->start();
    server_.setEngine(*engine_, *card_);
    osc_.setEngine(*engine_);
    if (ports_)
        startMidi();
    emit cardOpened(card_->displayName());
}

// "<card>.<what>.json"
QString Service::pathBesideMix(const char *what) const
{
    QString path = store_.path(card_->identity());
    return path.replace(path.lastIndexOf(QLatin1Char('.')), 1, QStringLiteral(".%1.").arg(QLatin1String(what)));
}

void Service::startMidi()
{
    mappings_.emplace(pathBesideMix("midi"));
    QString warning;
    const MidiSetup setup = mappings_->load(&warning);
    midi_ = std::make_unique<MidiControl>(
        *engine_, *ports_, setup,
        [this](const MidiSetup &changed) { return mappings_->save(changed); });
    if (!warning.isEmpty())
        midi_->setFileProblem(warning);
    server_.setMidi(*midi_);
    midi_->start(); // which starts the ports
}

} // namespace hdsp
