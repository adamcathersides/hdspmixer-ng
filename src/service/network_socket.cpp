// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/network_socket.h"

#include <QNetworkInterface>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

auto isChosenBy(const NetworkSettings &settings)
{
    return [&settings](const NetworkChoice &choice) {
        return choice.interface == settings.interface && choice.network == settings.network;
    };
}

} // namespace

std::vector<NetworkChoice> networkChoices()
{
    std::vector<NetworkChoice> choices;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        if (!interface.flags().testFlags(QNetworkInterface::IsUp | QNetworkInterface::IsRunning))
            continue;
        const bool loopback = interface.flags().testFlag(QNetworkInterface::IsLoopBack);
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            const QHostAddress address = entry.ip();
            const int length = entry.prefixLength();
            // With 32 there is nobody else in it.
            if (address.protocol() != QAbstractSocket::IPv4Protocol || length < 1 || length > 31)
                continue;
            const QHostAddress network(address.toIPv4Address() & (~quint32(0) << (32 - length)));
            choices.push_back({ interface.name(), QStringLiteral("%1/%2").arg(network.toString()).arg(length),
                                address, loopback, interface.index() });
        }
    }
    std::stable_partition(choices.begin(), choices.end(),
                          [](const NetworkChoice &choice) { return !choice.loopback; });
    return choices;
}

NetworkSocket::NetworkSocket(NetworkChoices choices, int lookMs)
    : choices_(std::move(choices))
{
    lookTimer_.setInterval(lookMs);
    connect(&lookTimer_, &QTimer::timeout, this, &NetworkSocket::look);
}

bool NetworkSocket::canUse(const NetworkSettings &settings, const NetworkSettings &present, QString *error) const
{
    const std::vector<NetworkChoice> choices = choices_();
    const bool same = settings.interface == present.interface && settings.network == present.network;
    if (!settings.on || same || std::any_of(choices.begin(), choices.end(), isChosenBy(settings)))
        return true;
    *error = QStringLiteral("This computer is not on the network %1 at %2.").arg(settings.network, settings.interface);
    return false;
}

void NetworkSocket::use(const NetworkSettings &settings)
{
    const bool samePort = settings.port == settings_.port;
    settings_ = settings;
    if (!samePort)
        leave();
    if (settings_.on && !settings_.interface.isEmpty()) {
        lookTimer_.start();
        look();
    } else {
        lookTimer_.stop();
        leave();
        show({});
    }
}

void NetworkSocket::look()
{
    const std::vector<NetworkChoice> choices = choices_();
    const auto wanted = isChosenBy(settings_);
    // One interface can have two addresses in a network: then the present one stays.
    if (wanted(choice_) && std::find(choices.begin(), choices.end(), choice_) != choices.end())
        return;
    leave();
    const auto choice = std::find_if(choices.begin(), choices.end(), wanted);
    if (choice == choices.end()) {
        show({ Waiting, QStringLiteral("This computer is not on the chosen network."), {}, 0 });
        return;
    }
    QAbstractSocket::SocketError reason{};
    QString text;
    if (const quint16 port = open(*choice, settings_.port, &reason, &text)) {
        choice_ = *choice;
        show({ Listening, {}, choice->address, port });
        return;
    }
    show({ Failed, reason == QAbstractSocket::AddressInUseError
                       ? QStringLiteral("Port %1 is in use by another program.").arg(settings_.port)
                       : QStringLiteral("Port %1 cannot be opened: %2.").arg(settings_.port).arg(text),
           {}, 0 });
}

void NetworkSocket::leave()
{
    close();
    choice_ = {};
}

bool NetworkSocket::inNetwork(const QHostAddress &address) const
{
    return address.isInSubnet(QHostAddress::parseSubnet(choice_.network));
}

NetworkEvent NetworkSocket::event() const
{
    return { status_.state,
             status_.state == Listening ? QStringLiteral("%1:%2").arg(status_.address.toString()).arg(status_.port)
                                        : QString(),
             status_.problem, choices_() };
}

void NetworkSocket::show(const Status &status)
{
    if (std::exchange(status_, status) != status)
        emit stateChanged();
}

} // namespace hdsp
