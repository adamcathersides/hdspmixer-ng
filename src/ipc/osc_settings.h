// SPDX-License-Identifier: GPL-2.0-or-later
// What the user has chosen for OSC: the network, the port and the devices.
#pragma once

#include "ipc/network_settings.h"

namespace hdsp {

struct OscDevice {
    QHostAddress address;
    quint16 feedbackPort = 0; // 0: only what it subscribes to
    bool operator==(const OscDevice &) const = default;
};

// Whether a device's fader has to pick up the present position before it moves a control
enum class OscPickup { Untold, Always, Never }; // Untold: if the device is not told our values

struct OscSettings : NetworkSettings {
    static constexpr size_t kMaxDevices = 16;

    OscSettings() : NetworkSettings(8000) {}
    bool anyDevice = false; // of the network, not only those in devices
    OscPickup pickup = OscPickup::Untold;
    std::vector<OscDevice> devices;
    bool operator==(const OscSettings &) const = default;
};

// What makes no sense gets its default, and then on is false. good says whether all did.
OscSettings oscFromJson(const QJsonObject &, bool *good = nullptr);
QJsonObject toJson(const OscSettings &);

} // namespace hdsp
