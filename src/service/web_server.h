// SPDX-License-Identifier: GPL-2.0-or-later
// Serves the mixer's page to browsers on the chosen network, and passes on their
// WebSockets. Knows nothing of what is said over them, nor of who is allowed.
#pragma once

#include "service/network_socket.h"

#include <QTcpServer>
#include <QWebSocketServer>

#include <set>

class QTcpSocket;
class QWebSocket;

namespace hdsp {

class WebServer : public NetworkSocket {
    Q_OBJECT
public:
    // Who has not asked for something after askMs is cut off.
    WebServer(NetworkChoices, int askMs);
    ~WebServer() override;

signals:
    // From our page, in a browser with this key. The receiver owns the socket.
    void connected(QWebSocket *, const QByteArray &key);

private:
    quint16 open(const NetworkChoice &, quint16 port, QAbstractSocket::SocketError *, QString *error) override;
    void close() override;
    void onConnection();
    void read(QTcpSocket *);
    void handOver(QTcpSocket *);
    bool isOurs(const QByteArray &host) const;

    const int askMs_;
    QTcpServer server_;
    QWebSocketServer webSockets_; // only does the handshake
    std::set<QTcpSocket *> asking_; // those that are not done yet
};

} // namespace hdsp
