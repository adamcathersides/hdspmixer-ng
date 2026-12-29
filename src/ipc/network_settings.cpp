// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/network_settings.h"

namespace hdsp {
namespace {

constexpr int kFirstPort = 1024;

// "192.0.2.0/24", and only written like that
bool isNetwork(const QString &text)
{
    const auto [address, length] = QHostAddress::parseSubnet(text);
    return address.protocol() == QAbstractSocket::IPv4Protocol
        && text == QStringLiteral("%1/%2").arg(address.toString()).arg(length);
}

} // namespace

std::optional<quint16> portFrom(const QJsonValue &value)
{
    const int port = value.toInt(-1); // -1 for fractions, too
    return port >= kFirstPort && port <= 65535 ? std::optional(quint16(port)) : std::nullopt;
}

void SettingsReader::readNetwork(NetworkSettings &settings)
{
    read("interface", &QJsonValue::isString, [&](const QJsonValue &value) {
        settings.interface = value.toString().left(64);
        return true;
    });
    read("network", &QJsonValue::isString, [&](const QJsonValue &value) {
        if (!isNetwork(value.toString()))
            return value.toString().isEmpty();
        settings.network = value.toString();
        return true;
    });
    read("port", &QJsonValue::isDouble, [&](const QJsonValue &value) {
        const std::optional<quint16> port = portFrom(value);
        settings.port = port.value_or(settings.port);
        return port.has_value();
    });
    read("on", &QJsonValue::isBool, [&](const QJsonValue &value) {
        settings.on = value.toBool();
        return true;
    });
    good_ &= !settings.on || (!settings.interface.isEmpty() && !settings.network.isEmpty());
    settings.on &= good_;
}

WebSettings webFromJson(const QJsonObject &json, bool *good)
{
    WebSettings settings;
    SettingsReader reader(json);
    reader.readNetwork(settings);
    if (good)
        *good = reader.good();
    return settings;
}

QJsonObject toJson(const NetworkSettings &settings)
{
    return { { QStringLiteral("on"), settings.on },
             { QStringLiteral("interface"), settings.interface },
             { QStringLiteral("network"), settings.network },
             { QStringLiteral("port"), settings.port } };
}

} // namespace hdsp
