// SPDX-License-Identifier: GPL-2.0-or-later
// A port on one chosen network, and on no other. What it is for, a derived class knows.
#pragma once

#include "ipc/network_settings.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <vector>

namespace hdsp {

using NetworkChoices = std::function<std::vector<NetworkChoice>()>;

// Those that are up, IPv4, one per address; loopback last.
std::vector<NetworkChoice> networkChoices();

class NetworkSocket : public QObject {
    Q_OBJECT
public:
    // False with a reason if it is to be on in a network that is not here, unless that is
    // the present one.
    bool canUse(const NetworkSettings &, const NetworkSettings &present, QString *error) const;
    // Opens, closes or moves. While on, it looks again and again whether the network is
    // there, and listens only then.
    void use(const NetworkSettings &);

    using enum NetworkEvent::State;
    NetworkEvent::State state() const { return status_.state; } // Waiting: that network is not here now
    QString problem() const { return status_.problem; }
    QHostAddress address() const { return status_.address; } // null unless it listens, as is the port
    quint16 port() const { return status_.port; }
    NetworkEvent event() const;

signals:
    void stateChanged(); // or the problem, address or port

protected:
    explicit NetworkSocket(NetworkChoices, int lookMs);

    // The port that it got, which is another one only for 0; or 0 with the reason.
    virtual quint16 open(const NetworkChoice &, quint16 port, QAbstractSocket::SocketError *, QString *error) = 0;
    virtual void close() = 0; // may be called when it is not open
    bool inNetwork(const QHostAddress &) const;

private:
    struct Status {
        NetworkEvent::State state = Off;
        QString problem;
        QHostAddress address;
        quint16 port = 0;
        bool operator==(const Status &) const = default;
    };

    void look();
    void leave(); // the network
    void show(const Status &);

    const NetworkChoices choices_;
    NetworkSettings settings_{ 0 };
    NetworkChoice choice_; // what it is open for
    Status status_;
    QTimer lookTimer_;
};

} // namespace hdsp
