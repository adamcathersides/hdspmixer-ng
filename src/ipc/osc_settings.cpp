// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/osc_settings.h"

#include <QJsonArray>

#include <algorithm>
#include <iterator>
#include <optional>

namespace hdsp {
namespace {

constexpr const char *kPickups[] = { "untold", "always", "never" }; // by OscPickup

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
    SettingsReader reader(json);
    reader.read("any", &QJsonValue::isBool, [&](const QJsonValue &value) {
        settings.anyDevice = value.toBool();
        return true;
    });
    reader.read("pickup", &QJsonValue::isString, [&](const QJsonValue &value) {
        const auto it = std::find(std::begin(kPickups), std::end(kPickups), value.toString());
        if (it == std::end(kPickups))
            return false;
        settings.pickup = OscPickup(it - std::begin(kPickups));
        return true;
    });
    reader.read("devices", &QJsonValue::isArray, [&](const QJsonValue &value) {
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
    reader.readNetwork(settings);
    if (allGood)
        *allGood = reader.good();
    return settings;
}

QJsonObject toJson(const OscSettings &settings)
{
    QJsonArray devices;
    for (const OscDevice &device : settings.devices)
        devices.append(QJsonObject{ { QStringLiteral("address"), device.address.toString() },
                                    { QStringLiteral("feedbackPort"), device.feedbackPort } });
    QJsonObject json = toJson(static_cast<const NetworkSettings &>(settings));
    json[QStringLiteral("any")] = settings.anyDevice;
    json[QStringLiteral("pickup")] = QLatin1String(kPickups[size_t(settings.pickup)]);
    json[QStringLiteral("devices")] = devices;
    return json;
}

} // namespace hdsp
