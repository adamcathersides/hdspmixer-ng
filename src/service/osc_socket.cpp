// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/osc_socket.h"

#include "osc/packet.h"

#include <QElapsedTimer>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QUdpSocket>

#include <utility>

namespace hdsp {
namespace {

constexpr qint64 kMaxPassNs = 1'000'000; // then others go first
constexpr int kReceiveBuffer = 256 * 1024;

} // namespace

OscSocket::OscSocket(NetworkChoices choices, int lookMs) : NetworkSocket(std::move(choices), lookMs) {}

OscSocket::~OscSocket() = default;

quint16 OscSocket::open(const NetworkChoice &choice, quint16 port, QAbstractSocket::SocketError *reason, QString *error)
{
    auto socket = std::make_unique<QUdpSocket>();
    if (!socket->bind(choice.address, port, QAbstractSocket::DontShareAddress)) {
        *reason = socket->error();
        *error = socket->errorString();
        return 0;
    }
    socket->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, kReceiveBuffer);
    connect(socket.get(), &QUdpSocket::readyRead, this, &OscSocket::read);
    socket_ = std::move(socket);
    interfaceIndex_ = uint(QNetworkInterface::interfaceIndexFromName(choice.interface));
    loopbackIndex_ = 0;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces())
        if (interface.flags().testFlag(QNetworkInterface::IsLoopBack))
            loopbackIndex_ = uint(interface.index());
    return socket_->localPort();
}

void OscSocket::close()
{
    if (!socket_)
        return;
    socket_->disconnect(this);
    socket_->close();
    socket_.release()->deleteLater(); // it may be what is calling us
}

void OscSocket::read()
{
    if (scheduled_)
        return;
    QElapsedTimer elapsed;
    elapsed.start();
    while (socket_ && socket_->hasPendingDatagrams()) {
        if (elapsed.nsecsElapsed() >= kMaxPassNs) {
            scheduled_ = true;
            QMetaObject::invokeMethod(
                this,
                [this] {
                    scheduled_ = false;
                    read();
                },
                Qt::QueuedConnection);
            return;
        }
        const QNetworkDatagram datagram = socket_->receiveDatagram(qint64(osc::kMaxPacket) + 1);
        const QByteArray data = datagram.data();
        if (data.isEmpty() || data.size() > qsizetype(osc::kMaxPacket) || datagram.senderPort() <= 0)
            continue;
        // Linux takes packets for our address from any interface.
        const uint index = datagram.interfaceIndex();
        if (index == 0 || (index != interfaceIndex_ && index != loopbackIndex_))
            continue;
        const QHostAddress from(datagram.senderAddress().toIPv4Address());
        if (inNetwork(from))
            emit received(data, from, quint16(datagram.senderPort()));
    }
}

bool OscSocket::send(const QHostAddress &to, quint16 port, std::span<const std::byte> data)
{
    if (!socket_)
        return false;
    if (!inNetwork(to))
        return true;
    return socket_->writeDatagram(reinterpret_cast<const char *>(data.data()), qint64(data.size()), to, port) >= 0
        || socket_->error() != QAbstractSocket::TemporaryError;
}

} // namespace hdsp
