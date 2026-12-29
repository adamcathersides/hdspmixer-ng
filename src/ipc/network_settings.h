// SPDX-License-Identifier: GPL-2.0-or-later
// Where the service can be reached from other devices, as the user has chosen it. For
// OSC and for browsers, each with its own.
#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <optional>
#include <vector>

namespace hdsp {

struct NetworkSettings {
    bool on = false;
    QString interface; // "eth0"; empty until chosen, and then it cannot be on
    QString network;   // "192.0.2.0/24", as it was when it was chosen
    quint16 port;
    explicit NetworkSettings(quint16 usualPort) : port(usualPort) {}
    bool operator==(const NetworkSettings &) const = default;
};

struct WebSettings : NetworkSettings {
    WebSettings() : NetworkSettings(8480) {}
};

// Reads settings member by member. What makes no sense keeps its default, and then on
// is false.
class SettingsReader {
public:
    explicit SettingsReader(const QJsonObject &json) : json_(json) {}

    // take gets the value if it is there and right, and says whether it makes sense.
    template<typename Take> void read(const char *name, bool (QJsonValue::*isRight)() const, Take take)
    {
        const QJsonValue value = json_[QLatin1String(name)];
        if (!value.isUndefined())
            good_ &= (value.*isRight)() && take(value);
    }
    void readNetwork(NetworkSettings &); // last: whether it is on depends on all others
    bool good() const { return good_; }

private:
    const QJsonObject json_;
    bool good_ = true;
};

std::optional<quint16> portFrom(const QJsonValue &); // 1024 to 65535

// good says whether all made sense.
WebSettings webFromJson(const QJsonObject &, bool *good = nullptr);
QJsonObject toJson(const NetworkSettings &);

// A network that this computer is on
struct NetworkChoice {
    QString interface, network; // "eth0", "192.0.2.0/24"
    QHostAddress address;       // ours
    bool loopback = false;
    int index = 0; // another one if the interface is made anew
    bool operator==(const NetworkChoice &) const = default;
};

// What the window is told about it, besides the settings
struct NetworkEvent {
    enum State { Off, Listening, Waiting, Failed }; // waiting for the network, or for a card
    State state = Off;
    QString at; // where it listens, else empty
    QString problem;
    std::vector<NetworkChoice> choices; // when this was sent
};

} // namespace hdsp
