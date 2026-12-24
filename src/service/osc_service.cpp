// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/osc_service.h"

#include <QElapsedTimer>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr int kVersion = 1;
constexpr int kStrangersMs = 300;

bool isGood(const QJsonObject &json)
{
    bool good = false;
    oscFromJson(json, &good);
    return good;
}

qint64 steadyMs()
{
    static const QElapsedTimer timer = [] {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return timer.elapsed();
}

} // namespace

OscService::OscService(const QString &configDir, std::function<std::vector<NetworkChoice>()> choices)
    : choices_(std::move(choices)), file_(configDir + QStringLiteral("/osc.json"), kVersion, isGood),
      socket_(choices_)
{
    if (const auto json = file_.load(&fileProblem_))
        settings_ = oscFromJson(*json);
    tickTimer_.setTimerType(Qt::PreciseTimer);
    tickTimer_.setInterval(OscRemote::kTickMs);
    connect(&tickTimer_, &QTimer::timeout, this, [this] {
        remote_->tick();
        if (!remote_->busy())
            tickTimer_.stop();
    });
    strangersTimer_.setSingleShot(true);
    strangersTimer_.setInterval(kStrangersMs);
    connect(&strangersTimer_, &QTimer::timeout, this, &OscService::changed);
    connect(&socket_, &OscSocket::stateChanged, this, &OscService::onSocketChanged);
    connect(&socket_, &OscSocket::received, this, &OscService::onReceived);
}

OscService::~OscService()
{
    socket_.disconnect(this);
    forgetPeers();
}

void OscService::setEngine(Engine &engine)
{
    remote_ = std::make_unique<OscRemote>(
        engine,
        [this](const QHostAddress &to, quint16 port, std::span<const std::byte> data) {
            return socket_.send(to, port, data);
        },
        steadyMs);
    connect(remote_.get(), &OscRemote::wake, &tickTimer_, qOverload<>(&QTimer::start));
    connect(remote_.get(), &OscRemote::strangersChanged, this, [this] {
        if (!strangersTimer_.isActive())
            strangersTimer_.start();
    });
    remote_->setPickup(settings_.pickup);
    socket_.use(settings_);
}

bool OscService::set(const OscSettings &settings, QString *error)
{
    const bool sameNetwork =
        settings.interface == settings_.interface && settings.network == settings_.network;
    const std::vector<NetworkChoice> choices = choices_();
    const bool isHere = std::any_of(choices.begin(), choices.end(), [&](const NetworkChoice &choice) {
        return choice.interface == settings.interface && choice.network == settings.network;
    });
    if (settings.on && !sameNetwork && !isHere) {
        *error = QStringLiteral("This computer is not on the network %1 at %2.")
                     .arg(settings.network, settings.interface);
        return false;
    }
    if (settings == settings_)
        return true;
    if (!settings.on || !sameNetwork || settings.port != settings_.port)
        forgetPeers();
    settings_ = settings;
    fileProblem_ = file_.save(toJson(settings_)) ? QString()
                                                 : QStringLiteral("The OSC settings could not be saved.");
    if (remote_) {
        remote_->setPickup(settings_.pickup);
        socket_.use(settings_);
        if (socket_.state() == OscSocket::Listening)
            remote_->setDevices(settings_.devices, settings_.anyDevice);
    }
    emit changed();
    return true;
}

// Those of one network are strangers in another.
void OscService::forgetPeers()
{
    if (remote_)
        remote_->setDevices({}, false);
    heard_ = false;
}

void OscService::onSocketChanged()
{
    forgetPeers();
    if (socket_.state() == OscSocket::Listening)
        remote_->setDevices(settings_.devices, settings_.anyDevice);
    emit changed();
}

void OscService::onReceived(const QByteArray &data, const QHostAddress &from, quint16 port)
{
    remote_->receive(data, from, port);
    if (!std::exchange(heard_, true))
        emit changed();
}

OscEvent OscService::event() const
{
    OscEvent event;
    event.settings = settings_;
    event.problem = socket_.problem();
    event.choices = choices_();
    event.heard = heard_;
    switch (socket_.state()) {
    case OscSocket::Off: break;
    case OscSocket::Waiting: event.state = OscEvent::Waiting; break;
    case OscSocket::Failed: event.state = OscEvent::Failed; break;
    case OscSocket::Listening: {
        event.state = OscEvent::Listening;
        event.at = QStringLiteral("%1:%2").arg(socket_.address().toString()).arg(socket_.port());
        const auto network = QHostAddress::parseSubnet(settings_.network);
        for (const QHostAddress &stranger : remote_->strangers())
            if (stranger.isInSubnet(network))
                event.strangers.push_back(stranger);
        break;
    }
    }
    if (settings_.on && !remote_) {
        event.state = OscEvent::Waiting;
        event.problem = QStringLiteral("There is no card yet.");
    }
    if (event.problem.isEmpty())
        event.problem = fileProblem_;
    return event;
}

} // namespace hdsp
