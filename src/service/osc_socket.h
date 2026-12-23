// SPDX-License-Identifier: GPL-2.0-or-later
// A UDP socket on one chosen network, and on no other. Knows nothing of OSC.
#pragma once

#include "service/osc_settings.h"

#include <QHostAddress>
#include <QObject>
#include <QTimer>

#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <vector>

class QUdpSocket;

namespace hdsp {

struct NetworkChoice {
    QString interface, network; // "eth0", "192.0.2.0/24"
    QHostAddress address;       // ours
    bool loopback = false;
    bool operator==(const NetworkChoice &) const = default;
};
// Those that are up, IPv4, one per address; loopback last.
std::vector<NetworkChoice> networkChoices();

class OscSocket : public QObject {
    Q_OBJECT
public:
    explicit OscSocket(std::function<std::vector<NetworkChoice>()> choices = networkChoices, int lookMs = 3000);
    ~OscSocket() override;

    // Opens, closes or moves. While on, it looks again and again whether the network is
    // there, and listens only then.
    void use(const OscSettings &);

    enum State { Off, Listening, Waiting, Failed }; // Waiting: that network is not here now
    State state() const { return status_.state; }
    QString problem() const { return status_.problem; }
    QHostAddress address() const { return status_.address; } // null unless it listens, as is the port
    quint16 port() const { return status_.port; }

    // False: try again later. What can never arrive counts as sent.
    bool send(const QHostAddress &, quint16 port, std::span<const std::byte>);

signals:
    // Only from the chosen network
    void received(const QByteArray &, const QHostAddress &from, quint16 port);
    void stateChanged(); // or the problem, address or port

private:
    struct Status {
        State state = Off;
        QString problem;
        QHostAddress address;
        quint16 port = 0;
        bool operator==(const Status &) const = default;
    };

    void look();
    void open(const NetworkChoice &);
    void close();
    void read();
    bool inNetwork(const QHostAddress &) const;
    void show(const Status &);

    const std::function<std::vector<NetworkChoice>()> choices_;
    OscSettings settings_;
    std::unique_ptr<QUdpSocket> socket_;
    NetworkChoice choice_; // what the socket is for
    uint interfaceIndex_ = 0, loopbackIndex_ = 0;
    bool scheduled_ = false; // read will be called
    Status status_;
    QTimer lookTimer_;
};

} // namespace hdsp
