// SPDX-License-Identifier: GPL-2.0-or-later
// A UDP socket on the chosen network. Knows nothing of OSC.
#pragma once

#include "service/network_socket.h"

#include <cstddef>
#include <memory>
#include <span>

class QUdpSocket;

namespace hdsp {

class OscSocket : public NetworkSocket {
    Q_OBJECT
public:
    explicit OscSocket(NetworkChoices = networkChoices, int lookMs = 3000);
    ~OscSocket() override;

    // False: try again later. What can never arrive counts as sent.
    bool send(const QHostAddress &, quint16 port, std::span<const std::byte>);

signals:
    // Only from the chosen network
    void received(const QByteArray &, const QHostAddress &from, quint16 port);

private:
    quint16 open(const NetworkChoice &, quint16 port, QAbstractSocket::SocketError *, QString *error) override;
    void close() override;
    void read();

    std::unique_ptr<QUdpSocket> socket_;
    uint interfaceIndex_ = 0, loopbackIndex_ = 0;
    bool scheduled_ = false; // read will be called
};

} // namespace hdsp
