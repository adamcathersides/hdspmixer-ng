// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/server.h"

#include "ipc/frame.h"

#include <QElapsedTimer>
#include <QLocalSocket>

#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <type_traits>
#include <utility>

namespace hdsp {
namespace {

constexpr int kMeterMs = 16;
constexpr qint64 kReadSize = 64 * 1024;
constexpr qint64 kMaxQueuedForMeters = 256 * 1024;
constexpr qint64 kMaxQueued = 8 * 1024 * 1024;
// A client with more to say has to wait for the others after this.
constexpr qint64 kMaxPassNs = 1'000'000;
constexpr int kCloseMs = 1000;
// Above the rounding of level times pan, below anything audible.
constexpr double kSameGain = 1e-9;

// Connects to a socket: 0, or the error.
int probe(const QByteArray &path)
{
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (size_t(path.size()) >= sizeof address.sun_path)
        return ENAMETOOLONG;
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return errno;
    const int result =
        ::connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof address) == 0 ? 0 : errno;
    ::close(fd);
    return result;
}

bool isSocket(const QByteArray &path)
{
    struct stat info{};
    return ::lstat(path.constData(), &info) == 0 && S_ISSOCK(info.st_mode);
}

} // namespace

// --- SocketClaim

SocketClaim::Result SocketClaim::claim(const QString &path, QString *error)
{
    const auto fail = [&](const QString &reason) {
        *error = QStringLiteral("Cannot use the socket %1: %2").arg(path, reason);
        return Failed;
    };
    const QByteArray file = QFile::encodeName(path);

    const int found = probe(file);
    if (found == 0 || found == EAGAIN) // EAGAIN: alive, but busy
        return InUse;
    if (found != ENOENT && found != ECONNREFUSED)
        return fail(QString::fromLocal8Bit(std::strerror(found)));
    if (found == ECONNREFUSED && !isSocket(file))
        return fail(QStringLiteral("there is another file of that name."));

    // Two services may start at the same time and find the same dead socket.
    lock_.setFileName(path + QLatin1String(".lock"));
    if (!lock_.open(QIODevice::ReadWrite))
        return fail(lock_.errorString());
    if (::flock(lock_.handle(), LOCK_EX | LOCK_NB) != 0) {
        const int reason = errno;
        lock_.close();
        return reason == EWOULDBLOCK ? InUse : fail(QString::fromLocal8Bit(std::strerror(reason)));
    }
    if (isSocket(file) && ::unlink(file.constData()) != 0)
        return fail(QString::fromLocal8Bit(std::strerror(errno)));
    return Ok;
}

// --- Server

struct Server::Client {
    const int id;
    QLocalSocket *const socket; // owned by the QLocalServer
    FrameReader reader;
    qint64 ack = 0; // the highest number of its requests
    bool greeted = false;
    bool meters = false;
    bool refused = false; // nothing it says counts any more
    bool gone = false;    // disconnected; what it sent before still counts
    bool scheduled = false;

    bool listens() const
    {
        return greeted && !refused && socket->state() == QLocalSocket::ConnectedState;
    }
};

Server::Server()
    : server_(this)
{
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server_, &QLocalServer::newConnection, this, &Server::onConnection);
    meterTimer_.setInterval(kMeterMs);
    meterTimer_.setTimerType(Qt::PreciseTimer);
    connect(&meterTimer_, &QTimer::timeout, this, &Server::sendMeters);
}

Server::~Server()
{
    // Closing the sockets must not call back into a half destroyed server.
    for (const auto &[id, client] : clients_)
        client->socket->disconnect(this);
}

void Server::setNoCardReason(const QString &reason)
{
    if (engine_ || reason == noCardReason_)
        return;
    noCardReason_ = reason;
    broadcast(Status{ false, std::nullopt, { reason } });
}

void Server::setEngine(Engine &engine, CardBackend &card)
{
    engine_ = &engine;
    card_ = &card;
    const auto sendState = [this] {
        const std::pair layout(engine_->speed(), engine_->expansion());
        if (layout_ != layout)
            ++g_;
        layout_ = layout;
        broadcast(state());
        updateMeterTimer();
    };
    connect(engine_, &Engine::changed, this, &Server::onChanged);
    connect(engine_, &Engine::nameChanged, this, &Server::onNameChanged);
    connect(engine_, &Engine::statusChanged, this, &Server::onStatusChanged);
    connect(engine_, &Engine::reset, this, sendState);
    sendState();
}

bool Server::listen(const QString &path, QString *error)
{
    if (server_.listen(path))
        return true;
    *error = QStringLiteral("Cannot use the socket %1: %2").arg(path, server_.errorString());
    return false;
}

void Server::onConnection()
{
    while (QLocalSocket *socket = server_.nextPendingConnection()) {
        const int id = ++lastId_;
        // The rest waits in the kernel, and then in the client.
        socket->setReadBufferSize(kReadSize);
        clients_.emplace(id, new Client{ id, socket, {} });
        connect(socket, &QLocalSocket::readyRead, this, [this, id] { process(id); });
        // Queued, because a socket can disconnect in the middle of a send to
        // all clients.
        connect(
            socket, &QLocalSocket::disconnected, this,
            [this, id] {
                clients_.at(id)->gone = true;
                process(id);
            },
            Qt::QueuedConnection);
        process(id); // it may have spoken, or left, already
    }
}

// Handles what a client sent, for a limited time. Removes it once it is gone and
// everything is handled.
void Server::process(int id)
{
    const auto it = clients_.find(id);
    if (it == clients_.end() || it->second->scheduled)
        return;
    Client &client = *it->second;

    QElapsedTimer elapsed;
    elapsed.start();
    bool more = true;
    while (more && elapsed.nsecsElapsed() < kMaxPassNs)
        more = processNext(client);

    if (more) {
        client.scheduled = true;
        QMetaObject::invokeMethod(
            this,
            [this, id] {
                clients_.at(id)->scheduled = false;
                process(id);
            },
            Qt::QueuedConnection);
    } else if (client.gone) {
        client.socket->deleteLater();
        clients_.erase(it);
        updateMeterTimer();
    }
}

bool Server::processNext(Client &client)
{
    if (client.refused)
        return false;
    std::optional<Frame> frame = client.reader.next();
    while (!frame && !client.reader.failed()) {
        if (client.socket->bytesAvailable() == 0) // perhaps it is not even open
            return false;
        client.reader.append(client.socket->read(kReadSize));
        frame = client.reader.next();
    }
    if (!frame) {
        refuse(client, QStringLiteral("The message is too long."));
        return false;
    }

    QString error;
    std::optional<Request> request;
    Numbers numbers;
    if (frame->type == quint8(FrameType::Json))
        request = parseRequest(frame->payload, &numbers, &error);
    else
        error = QStringLiteral("Unknown frame type %1.").arg(frame->type);

    // Before the changes it makes are sent. A refused request is processed too.
    client.ack = std::max(client.ack, numbers.n);
    if (request)
        handle(client, *request, numbers);
    else
        send(client, Error{ error });
    return true;
}

void Server::handle(Client &client, const Request &request, Numbers numbers)
{
    if (const Hello *hello = std::get_if<Hello>(&request)) {
        if (hello->version != kProtocolVersion) {
            refuse(client, QStringLiteral("This service speaks version %1 of the protocol, not %2.")
                               .arg(kProtocolVersion)
                               .arg(hello->version),
                   kProtocolVersion);
            return;
        }
        client.greeted = true;
        send(client, state());
        return;
    }
    if (!client.greeted) {
        send(client, Error{ QStringLiteral("Say hello first.") });
        return;
    }
    if (const SubscribeMeters *meters = std::get_if<SubscribeMeters>(&request)) {
        client.meters = meters->on;
        updateMeterTimer();
        return;
    }
    if (!engine_) {
        send(client, Error{ noCardReason_ });
        return;
    }
    // Meant for the channels of another layout. The client has the new state by
    // now, or will find it next.
    if (numbers.g != g_)
        return;

    std::visit(
        [&](const auto &message) {
            using T = std::decay_t<decltype(message)>;
            if constexpr (std::is_same_v<T, SetParam>) {
                set(client, message);
            } else if constexpr (std::is_same_v<T, SetCell>) {
                setCell(client, message, numbers.n > 0);
            } else if constexpr (std::is_same_v<T, RestoreSend>) {
                restoreSend(client, message);
            } else if constexpr (std::is_same_v<T, ChannelName>) {
                setName(client, message);
            } else if constexpr (std::is_same_v<T, ReadCard>) {
                if (engine_->cardPresent())
                    engine_->readFromCard();
                else
                    send(client, Error{ QStringLiteral("The card is not connected.") });
            }
        },
        request);
}

// The sender already shows what it sent, so it is told only what differs from
// that, even if nothing changed here. The others are told by onChanged.
void Server::set(Client &client, const SetParam &message)
{
    ownChanges_.clear();
    engine_->set(message.id, message.value, client.id);
    const std::optional<double> stored = engine_->mixer().get(message.id);
    if (!stored) {
        send(client, Error{ QStringLiteral("There is no control %1.")
                                .arg(QString::fromStdString(toPath(message.id))) });
        return;
    }

    std::vector<Change> news;
    if (*stored != message.value)
        news.push_back({ message.id, *stored });
    std::copy_if(ownChanges_.begin(), ownChanges_.end(), std::back_inserter(news),
                 [&](const Change &change) { return change.id != message.id; });
    if (!news.empty())
        send(client, Changed{ news });
}

// The sender works out level and pan of the send like the engine does. If the
// cell did not get the gain it asked for it is told both, and a linked strip's
// values always. But another client may have changed the send meanwhile, and then
// the sender's result is not ours. So if the request has a number, which lets the
// sender recognise an outdated answer, it is always told both.
void Server::setCell(Client &client, const SetCell &message, bool numbered)
{
    ownChanges_.clear();
    engine_->setCell(message.row, message.ch, message.outCh, message.gain, client.id);
    const Mixer &mixer = engine_->mixer();
    const ParamId level{ Kind::SendLevel, message.row, message.ch, message.outCh / 2 };
    const ParamId pan{ Kind::SendPan, message.row, message.ch, message.outCh / 2 };
    if (!mixer.get(level)) {
        send(client, Error{ QStringLiteral("There is no such cell.") });
        return;
    }

    std::vector<Change> news;
    const double stored = mixer.cell(message.row, message.ch, message.outCh);
    if (numbered || std::abs(stored - message.gain) > kSameGain)
        news = { { level, *mixer.get(level) }, { pan, *mixer.get(pan) } };
    std::copy_if(ownChanges_.begin(), ownChanges_.end(), std::back_inserter(news),
                 [&](const Change &change) { return change.id != level && change.id != pan; });
    if (!news.empty())
        send(client, Changed{ news });
}

// The sender is always told all values that it has set at its own place, because
// only then does it learn that this was refused.
void Server::restoreSend(Client &client, const RestoreSend &message)
{
    engine_->restoreSend(message.row, message.ch, message.pair, message.state, client.id);
    std::vector<Change> values;
    for (int ch : { message.ch, message.ch ^ 1 }) {
        if (ch != message.ch && !message.state.partnerPan)
            break;
        for (Kind kind : { Kind::SendLevel, Kind::SendPan }) {
            const ParamId id{ kind, message.row, ch, message.pair };
            if (const std::optional<double> value = engine_->mixer().get(id))
                values.push_back({ id, *value });
        }
    }
    if (values.empty())
        send(client, Error{ QStringLiteral("There is no such send.") });
    else
        send(client, Changed{ values });
}

void Server::setName(Client &client, const ChannelName &message)
{
    engine_->setName(message.row, message.ch, message.name, client.id);
    const QString stored = engine_->name(message.row, message.ch);
    if (stored.isEmpty())
        send(client, Error{ QStringLiteral("There is no such channel.") });
    else if (stored != message.name)
        send(client, ChannelName{ message.row, message.ch, stored });
}

void Server::onChanged(const std::vector<Change> &changes, int origin)
{
    if (origin != 0)
        ownChanges_ = changes;
    broadcast(Changed{ changes }, origin);
}

void Server::onNameChanged(Row row, int ch, const QString &name, int origin)
{
    broadcast(ChannelName{ row, ch, name }, origin);
}

void Server::onStatusChanged()
{
    broadcast(Status{ engine_->cardPresent(), engine_->speed(), engine_->warnings() });
    updateMeterTimer();
}

void Server::updateMeterTimer()
{
    const bool wanted = engine_ && engine_->cardPresent()
        && !engine_->mixer().layout().pairs.empty()
        && std::any_of(clients_.begin(), clients_.end(), [](const auto &entry) {
               return entry.second->meters && entry.second->listens();
           });
    if (!wanted)
        meterTimer_.stop();
    else if (!meterTimer_.isActive())
        meterTimer_.start();
}

void Server::sendMeters()
{
    if (!card_->readMeters(engine_->mixer().layout(), meters_))
        return;
    const QByteArray frame =
        encodeFrame(FrameType::Meters, encodeMeters(meters_.peak, meters_.rms, meters_.over));
    for (const auto &[id, client] : clients_)
        if (client->meters && client->listens()
            && client->socket->bytesToWrite() <= kMaxQueuedForMeters)
            client->socket->write(frame);
}

void Server::send(Client &client, const Event &event)
{
    sendFrame(client, encodeFrame(FrameType::Json, buildEvent(event, client.ack)));
}

void Server::sendFrame(Client &client, const QByteArray &frame)
{
    if (client.refused || client.socket->state() != QLocalSocket::ConnectedState)
        return;
    if (client.socket->bytesToWrite() + frame.size() > kMaxQueued) {
        client.refused = true;
        client.socket->abort();
        return;
    }
    client.socket->write(frame);
}

void Server::broadcast(const Event &event, int except)
{
    QByteArray frame; // made only if somebody listens
    qint64 ack = 0; // in the frame
    for (const auto &[id, client] : clients_) {
        if (id == except || !client->listens())
            continue;
        if (frame.isEmpty() || ack != client->ack) {
            ack = client->ack;
            frame = encodeFrame(FrameType::Json, buildEvent(event, ack));
        }
        sendFrame(*client, frame);
    }
}

void Server::refuse(Client &client, const QString &reason, std::optional<int> version)
{
    send(client, Error{ reason, version });
    client.refused = true;
    // Waits until the client has read the reason, but not forever.
    client.socket->disconnectFromServer();
    QTimer::singleShot(kCloseMs, client.socket, [socket = client.socket] { socket->abort(); });
}

State Server::state() const
{
    if (!engine_)
        return { { std::nullopt, {}, {}, {}, false }, {}, {}, {}, { noCardReason_ }, g_ };

    const Layout &layout = engine_->mixer().layout();
    State state{ { card_->type(), engine_->speed(), engine_->expansion(), card_->displayName(),
                   engine_->cardPresent() },
                 layout, {}, engine_->mixer().all(), engine_->warnings(), g_ };
    const auto addNames = [&](Row row, const std::vector<Channel> &channels) {
        for (int ch = 0; ch < int(channels.size()); ++ch)
            if (const QString name = engine_->name(row, ch);
                name != QString::fromStdString(channels[size_t(ch)].name))
                state.names.push_back({ row, ch, name });
    };
    addNames(Row::Input, layout.inputs);
    addNames(Row::Playback, layout.playbacks);
    addNames(Row::Output, layout.outputs);
    return state;
}

} // namespace hdsp
