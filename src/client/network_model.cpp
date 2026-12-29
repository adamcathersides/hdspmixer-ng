// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/network_model.h"

#include <QVariantMap>

#include <utility>

namespace hdsp {

QString NetworkModel::state() const
{
    constexpr const char *kStates[] = { "off", "listening", "waiting", "failed" };
    return QLatin1String(kStates[size_t(event().state)]);
}

void NetworkModel::show()
{
    const NetworkSettings &present = network();
    QVariantList choices;
    for (const NetworkChoice &choice : event().choices)
        choices.append(QVariantMap{ { QStringLiteral("address"), choice.address.toString() },
                                    { QStringLiteral("interface"), choice.interface },
                                    { QStringLiteral("network"), choice.network },
                                    { QStringLiteral("loopback"), choice.loopback },
                                    { QStringLiteral("chosen"),
                                      present.on && choice.interface == present.interface
                                          && choice.network == present.network } });
    if (std::exchange(choices_, choices) != choices)
        emit choicesChanged();
    emit changed();
}

void NetworkModel::listenOn(const QString &interface, const QString &network)
{
    NetworkSettings settings = this->network();
    settings.on = true;
    settings.interface = interface;
    settings.network = network;
    changeNetwork(settings);
}

void NetworkModel::turnOff()
{
    NetworkSettings settings = network();
    settings.on = false;
    changeNetwork(settings);
}

void NetworkModel::setPort(int port)
{
    if (!isPort(port))
        return;
    NetworkSettings settings = network();
    settings.port = quint16(port);
    changeNetwork(settings);
}

} // namespace hdsp
