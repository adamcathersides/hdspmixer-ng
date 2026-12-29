// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/osc_model.h"

#include <QVariantMap>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr const char *kPickups[] = { "untold", "always", "never" }; // by OscPickup

} // namespace

QString OscModel::pickup() const
{
    return QLatin1String(kPickups[size_t(event_.settings.pickup)]);
}

void OscModel::set(const OscEvent &event)
{
    event_ = event;
    QVariantList devices;
    for (const OscDevice &device : event.settings.devices)
        devices.append(QVariantMap{ { QStringLiteral("address"), device.address.toString() },
                                    { QStringLiteral("feedbackPort"), device.feedbackPort } });
    QStringList strangers;
    for (const QHostAddress &stranger : event.strangers)
        strangers.append(stranger.toString());
    // Each by itself: what shows a list makes its items anew when that changes, and
    // somebody may be typing in one.
    if (std::exchange(devices_, devices) != devices)
        emit devicesChanged();
    if (std::exchange(strangers_, strangers) != strangers)
        emit strangersChanged();
    show();
}

void OscModel::change(const OscSettings &settings)
{
    if (settings == event_.settings)
        return;
    OscEvent event = event_;
    event.settings = settings;
    std::erase_if(event.strangers, [&](const QHostAddress &stranger) {
        return settings.anyDevice
            || std::any_of(settings.devices.begin(), settings.devices.end(),
                           [&](const OscDevice &device) { return device.address == stranger; });
    });
    set(event);
    emit wanted(SetOsc{ settings });
}

void OscModel::refresh()
{
    emit wanted(GetOsc{});
}

void OscModel::changeNetwork(const NetworkSettings &network)
{
    OscSettings settings = event_.settings;
    static_cast<NetworkSettings &>(settings) = network;
    change(settings);
}

void OscModel::setAnyDevice(bool any)
{
    OscSettings settings = event_.settings;
    settings.anyDevice = any;
    change(settings);
}

void OscModel::setPickup(const QString &pickup)
{
    const auto it = std::find(std::begin(kPickups), std::end(kPickups), pickup);
    if (it == std::end(kPickups))
        return;
    OscSettings settings = event_.settings;
    settings.pickup = OscPickup(it - std::begin(kPickups));
    change(settings);
}

void OscModel::allow(const QString &address)
{
    OscSettings settings = event_.settings;
    const QHostAddress device(address);
    const bool known = std::any_of(settings.devices.begin(), settings.devices.end(),
                                   [&](const OscDevice &other) { return other.address == device; });
    if (known || device.isNull())
        return;
    settings.devices.push_back({ device, 0 }); // too many, the service refuses
    change(settings);
}

void OscModel::remove(const QString &address)
{
    OscSettings settings = event_.settings;
    std::erase_if(settings.devices,
                  [&](const OscDevice &device) { return device.address == QHostAddress(address); });
    change(settings);
}

void OscModel::setFeedbackPort(const QString &address, int port)
{
    if (port != 0 && !isPort(port))
        return;
    OscSettings settings = event_.settings;
    for (OscDevice &device : settings.devices)
        if (device.address == QHostAddress(address))
            device.feedbackPort = quint16(port);
    change(settings);
}

} // namespace hdsp
