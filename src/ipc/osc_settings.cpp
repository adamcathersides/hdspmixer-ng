// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/osc_settings.h"

#include <QJsonArray>

#include <algorithm>
#include <iterator>
#include <optional>

namespace hdsp {
namespace {

constexpr int kFirstPort = 1024;
constexpr const char *kPickups[] = { "untold", "always", "never" }; // by OscPickup

// "192.0.2.0/24", and only written like that
bool isNetwork(const QString &text)
{
    const auto [address, length] = QHostAddress::parseSubnet(text);
    return address.protocol() == QAbstractSocket::IPv4Protocol
        && text == QStringLiteral("%1/%2").arg(address.toString()).arg(length);
}

std::optional<quint16> portFrom(const QJsonValue &value)
{
    const int port = value.toInt(-1); // -1 for fractions, too
    return port >= kFirstPort && port <= 65535 ? std::optional(quint16(port)) : std::nullopt;
}

std::optional<OscDevice> deviceFrom(const QJsonValue &value)
{
    OscDevice device{ QHostAddress(value[QLatin1String("address")].toString()) };
    if (device.address.protocol() != QAbstractSocket::IPv4Protocol || device.address.isMulticast()
        || device.address.isBroadcast() || device.address == QHostAddress(QHostAddress::AnyIPv4))
        return std::nullopt;
    const QJsonValue port = value[QLatin1String("feedbackPort")];
    if (!port.isUndefined() && port != QJsonValue(0)) {
        const std::optional<quint16> given = portFrom(port);
        if (!given)
            return std::nullopt;
        device.feedbackPort = *given;
    }
    return device;
}

} // namespace

OscSettings oscFromJson(const QJsonObject &json, bool *allGood)
{
    OscSettings settings;
    bool good = true;
    const auto read = [&](const char *name, bool (QJsonValue::*isRight)() const, auto take) {
        const QJsonValue value = json[QLatin1String(name)];
        if (!value.isUndefined())
            good &= (value.*isRight)() && take(value);
    };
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
    read("any", &QJsonValue::isBool, [&](const QJsonValue &value) {
        settings.anyDevice = value.toBool();
        return true;
    });
    read("pickup", &QJsonValue::isString, [&](const QJsonValue &value) {
        const auto it = std::find(std::begin(kPickups), std::end(kPickups), value.toString());
        if (it == std::end(kPickups))
            return false;
        settings.pickup = OscPickup(it - std::begin(kPickups));
        return true;
    });
    read("devices", &QJsonValue::isArray, [&](const QJsonValue &value) {
        bool eachGood = true;
        for (const QJsonValue &entry : value.toArray()) {
            const std::optional<OscDevice> device = deviceFrom(entry);
            const bool wanted = device && settings.devices.size() < OscSettings::kMaxDevices
                && std::none_of(settings.devices.begin(), settings.devices.end(),
                                [&](const OscDevice &other) { return other.address == device->address; });
            eachGood &= wanted;
            if (wanted)
                settings.devices.push_back(*device);
        }
        return eachGood;
    });
    bool on = false;
    read("on", &QJsonValue::isBool, [&](const QJsonValue &value) {
        on = value.toBool();
        return true;
    });
    good &= !on || (!settings.interface.isEmpty() && !settings.network.isEmpty());
    settings.on = on && good;
    if (allGood)
        *allGood = good;
    return settings;
}

QJsonObject toJson(const OscSettings &settings)
{
    QJsonArray devices;
    for (const OscDevice &device : settings.devices)
        devices.append(QJsonObject{ { QStringLiteral("address"), device.address.toString() },
                                    { QStringLiteral("feedbackPort"), device.feedbackPort } });
    return { { QStringLiteral("on"), settings.on },
             { QStringLiteral("interface"), settings.interface },
             { QStringLiteral("network"), settings.network },
             { QStringLiteral("port"), settings.port },
             { QStringLiteral("any"), settings.anyDevice },
             { QStringLiteral("pickup"), QLatin1String(kPickups[size_t(settings.pickup)]) },
             { QStringLiteral("devices"), devices } };
}

} // namespace hdsp
