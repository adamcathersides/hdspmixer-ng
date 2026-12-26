// SPDX-License-Identifier: GPL-2.0-or-later
// What the user has chosen for OSC: the network, the port and the devices.
#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QString>

#include <vector>

namespace hdsp {

struct OscDevice {
    QHostAddress address;
    quint16 feedbackPort = 0; // 0: only what it subscribes to
    bool operator==(const OscDevice &) const = default;
};

// Whether a device's fader has to pick up the present position before it moves a control
enum class OscPickup { Untold, Always, Never }; // Untold: if the device is not told our values

struct OscSettings {
    static constexpr size_t kMaxDevices = 16;

    bool on = false;
    QString interface; // "eth0"; empty until chosen, and then it cannot be on
    QString network;   // "192.0.2.0/24", as it was when it was chosen
    quint16 port = 8000;
    bool anyDevice = false; // of the network, not only those in devices
    OscPickup pickup = OscPickup::Untold;
    std::vector<OscDevice> devices;
    bool operator==(const OscSettings &) const = default;
};

// What makes no sense gets its default, and then on is false. good says whether all did.
OscSettings oscFromJson(const QJsonObject &, bool *good = nullptr);
QJsonObject toJson(const OscSettings &);

// A network that this computer is on
struct NetworkChoice {
    QString interface, network; // "eth0", "192.0.2.0/24"
    QHostAddress address;       // ours
    bool loopback = false;
    int index = 0; // another one if the interface is made anew
    bool operator==(const NetworkChoice &) const = default;
};

} // namespace hdsp
