// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/osc_socket.h"

#include "osc/packet.h"

#include <QElapsedTimer>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QUdpSocket>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr qint64 kMaxPassNs = 1'000'000; // then others go first
constexpr int kReceiveBuffer = 256 * 1024;

} // namespace

std::vector<NetworkChoice> networkChoices()
{
    std::vector<NetworkChoice> choices;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        if (!interface.flags().testFlags(QNetworkInterface::IsUp | QNetworkInterface::IsRunning))
            continue;
        const bool loopback = interface.flags().testFlag(QNetworkInterface::IsLoopBack);
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            const QHostAddress address = entry.ip();
            const int length = entry.prefixLength();
            // With 32 there is nobody else in it.
            if (address.protocol() != QAbstractSocket::IPv4Protocol || length < 1 || length > 31)
                continue;
            const QHostAddress network(address.toIPv4Address() & (~quint32(0) << (32 - length)));
            choices.push_back({ interface.name(), QStringLiteral("%1/%2").arg(network.toString()).arg(length),
                                address, loopback, interface.index() });
        }
    }
    std::stable_partition(choices.begin(), choices.end(),
                          [](const NetworkChoice &choice) { return !choice.loopback; });
    return choices;
}

OscSocket::OscSocket(std::function<std::vector<NetworkChoice>()> choices, int lookMs)
    : choices_(std::move(choices))
{
    lookTimer_.setInterval(lookMs);
    connect(&lookTimer_, &QTimer::timeout, this, &OscSocket::look);
}

OscSocket::~OscSocket() = default;

void OscSocket::use(const OscSettings &settings)
{
    const bool samePort = settings.port == settings_.port;
    settings_ = settings;
    if (!samePort)
        close();
    if (settings_.on && !settings_.interface.isEmpty()) {
        lookTimer_.start();
        look();
    } else {
        lookTimer_.stop();
        close();
        show({});
    }
}

void OscSocket::look()
{
    const std::vector<NetworkChoice> choices = choices_();
    const auto wanted = [&](const NetworkChoice &choice) {
        return choice.interface == settings_.interface && choice.network == settings_.network;
    };
    // One interface can have two addresses in a network: then the present one stays.
    if (socket_ && wanted(choice_) && std::find(choices.begin(), choices.end(), choice_) != choices.end())
        return;
    close();
    const auto choice = std::find_if(choices.begin(), choices.end(), wanted);
    if (choice == choices.end())
        show({ Waiting, QStringLiteral("This computer is not on the chosen network."), {}, 0 });
    else
        open(*choice);
}

void OscSocket::open(const NetworkChoice &choice)
{
    auto socket = std::make_unique<QUdpSocket>();
    if (!socket->bind(choice.address, settings_.port, QAbstractSocket::DontShareAddress)) {
        show({ Failed, socket->error() == QAbstractSocket::AddressInUseError
                           ? QStringLiteral("Port %1 is in use by another program.").arg(settings_.port)
                           : QStringLiteral("Port %1 cannot be opened: %2.").arg(settings_.port).arg(socket->errorString()),
               {}, 0 });
        return;
    }
    socket->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, kReceiveBuffer);
    connect(socket.get(), &QUdpSocket::readyRead, this, &OscSocket::read);
    socket_ = std::move(socket);
    choice_ = choice;
    interfaceIndex_ = uint(QNetworkInterface::interfaceIndexFromName(choice.interface));
    loopbackIndex_ = 0;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces())
        if (interface.flags().testFlag(QNetworkInterface::IsLoopBack))
            loopbackIndex_ = uint(interface.index());
    show({ Listening, {}, socket_->localAddress(), socket_->localPort() });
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

bool OscSocket::inNetwork(const QHostAddress &address) const
{
    return address.isInSubnet(QHostAddress::parseSubnet(choice_.network));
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

void OscSocket::show(const Status &status)
{
    if (std::exchange(status_, status) != status)
        emit stateChanged();
}

} // namespace hdsp
