// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/service.h"

#include <utility>

namespace hdsp {

Service::Service(CardOpener opener, const QString &configDir,
                 std::function<bool()> otherMixerRunning, int retryMs)
    : opener_(std::move(opener)), otherMixerRunning_(std::move(otherMixerRunning)),
      store_(configDir), osc_(configDir)
{
    server_.setOsc(osc_);
    retryTimer_.setSingleShot(true);
    retryTimer_.setInterval(retryMs);
    connect(&retryTimer_, &QTimer::timeout, this, &Service::openCard);
}

bool Service::listen(const QString &path, QString *error)
{
    return server_.listen(path, error);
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
    engine_ = std::make_unique<Engine>(*card_, store_, otherMixerRunning_);
    engine_->start();
    server_.setEngine(*engine_, *card_);
    osc_.setEngine(*engine_);
    emit cardOpened(card_->displayName());
}

} // namespace hdsp
