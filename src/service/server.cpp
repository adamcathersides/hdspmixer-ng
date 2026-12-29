// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/server.h"

#include "core/gain.h"
#include "ipc/frame.h"
#include "service/card_settings.h"
#include "service/midi_clients.h"
#include "service/osc_service.h"
#include "service/web_service.h"

#include <QElapsedTimer>
#include <QLocalSocket>

#include <poll.h>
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

constexpr ParamId kTalkback{ Kind::Talkback };

Error noControl(const ParamId &id)
{
    return { QStringLiteral("There is no control %1.").arg(QString::fromStdString(toPath(id))) };
}

// Whether the other end is closed, even if there is still something to read.
bool hungUp(const QLocalSocket &socket)
{
    if (socket.state() != QLocalSocket::ConnectedState)
        return true;
    pollfd end{ int(socket.socketDescriptor()), POLLRDHUP, 0 };
    return ::poll(&end, 1, 0) != 0;
}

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
    connect(engine_, &Engine::rolesChanged, this,
            [this] { broadcast(RolesEvent{ engine_->mixer().roles() }); });
    connect(engine_, &Engine::groupsChanged, this,
            [this] { broadcast(GroupsEvent{ engine_->groups() }); });
    connect(engine_, &Engine::snapshotsChanged, this, [this] { broadcast(snapshots()); });
    connect(engine_, &Engine::historyChanged, this, [this] { broadcast(history()); });
    connect(engine_, &Engine::reset, this, sendState);
    sendState();
}

void Server::setMidi(MidiMappings &midi)
{
    midi_ = std::make_unique<MidiClients>(
        *engine_, midi,
        [this](int id, const Event &event) {
            if (const auto it = clients_.find(id); it != clients_.end())
                send(*it->second, event);
        },
        [this](const Event &event) { broadcast(event); });
    broadcast(this->midi());
}

void Server::setOsc(OscService &osc)
{
    osc_ = &osc;
    connect(osc_, &OscService::changed, this, [this] { broadcast(osc_->event()); });
    connect(osc_, &OscService::metersWanted, this, &Server::updateMeterTimer);
}

void Server::setWeb(WebService &web)
{
    web_ = &web;
    connect(web_, &WebService::changed, this, [this] { broadcast(web_->event()); });
}

void Server::setCardSettings(CardSettings &settings)
{
    cardSettings_ = &settings;
    connect(cardSettings_, &CardSettings::changed, this, [this] { broadcast(Event{ cardSettings_->event() }); });
    updateWatch();
}

void Server::updateWatch()
{
    if (cardSettings_)
        cardSettings_->watch(std::any_of(clients_.begin(), clients_.end(),
                                         [](const auto &entry) { return entry.second->listens(); }));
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
    // However it left, and before its last requests: they may take long.
    if (holdsTalkback(client) && hungUp(*client.socket))
        engine_->releaseTalk(id);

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
        if (midi_)
            midi_->left(id); // after its last requests, one of which may start to learn
        client.socket->deleteLater();
        clients_.erase(it);
        updateMeterTimer();
        updateWatch();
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
    if (request) {
        handle(client, *request, numbers);
    } else {
        send(client, Error{ error });
        if (holdsTalkback(client))
            letGoOfTalkback(client); // that may be what it wanted to say
    }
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
        updateWatch(); // first, so that the state is of now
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
    if (osc_ && std::holds_alternative<GetOsc>(request)) {
        send(client, osc_->event());
        return;
    }
    if (web_ && std::holds_alternative<GetWeb>(request)) {
        send(client, web_->event());
        return;
    }
    QString error;
    // With the present settings: it may show what it asked for already.
    const auto refuseIt = [&](const Event &present) {
        send(client, Error{ error });
        send(client, present);
    };
    if (const SetOsc *osc = std::get_if<SetOsc>(&request); osc && osc_) {
        if (!osc_->set(osc->settings, &error))
            refuseIt(osc_->event());
        return;
    }
    if (const SetWeb *web = std::get_if<SetWeb>(&request); web && web_) {
        if (!web_->set(web->settings, &error))
            refuseIt(web_->event());
        return;
    }
    if (const WebAllow *browser = std::get_if<WebAllow>(&request); browser && web_) {
        if (!web_->allow(browser->id, &error))
            refuseIt(web_->event());
        return;
    }
    if (const WebRemove *browser = std::get_if<WebRemove>(&request); browser && web_) {
        web_->remove(browser->id);
        return;
    }
    if (const SetWebColors *theme = std::get_if<SetWebColors>(&request)) {
        if (web_)
            web_->setColors(theme->colors);
        return;
    }
    if (!engine_) {
        send(client, Error{ noCardReason_ });
        return;
    }
    if (const SetCardControl *control = std::get_if<SetCardControl>(&request)) {
        if (!cardSettings_ || !cardSettings_->set(control->name, control->value, &error))
            send(client, Error{ error });
        return;
    }
    if (std::holds_alternative<ForgetCardSettings>(request)) {
        if (cardSettings_)
            cardSettings_->forget();
        return;
    }
    const SetParam *const param = std::get_if<SetParam>(&request);
    const bool aboutTalkback = param && param->id == kTalkback;
    // In any layout. The state with the present one says that talkback is on, so
    // everyone is told, the sender as well.
    if (aboutTalkback && limited(Kind::Talkback, param->value) == 0.0) {
        letGoOfTalkback(client);
        return;
    }
    // Meant for the channels of another layout. The client has the new state by
    // now, or will find it next.
    if (needsLayout(request) && numbers.g != g_)
        return;
    if (aboutTalkback) {
        startTalking(client, *param);
        return;
    }

    std::visit(
        [&](const auto &message) {
            using T = std::decay_t<decltype(message)>;
            if constexpr (std::is_same_v<T, SetParam>) {
                set(client, message, numbers.e);
            } else if constexpr (std::is_same_v<T, SetCell>) {
                setCell(client, message, numbers);
            } else if constexpr (std::is_same_v<T, RestoreSend>) {
                restoreSend(client, message, numbers.e);
            } else if constexpr (std::is_same_v<T, Hold>) {
                hold(client, message, numbers.e);
            } else if constexpr (std::is_same_v<T, ChannelName>) {
                setName(client, message);
            } else if constexpr (std::is_same_v<T, SetRole>) {
                setRole(client, message);
            } else if constexpr (std::is_same_v<T, SetTalkInput>) {
                setTalkInput(client, message);
            } else if constexpr (std::is_same_v<T, SetGroupMember>) {
                setGroupMember(client, message);
            } else if constexpr (std::is_same_v<T, SnapshotAction>) {
                act(client, message);
            } else if constexpr (std::is_same_v<T, Undo>) {
                engine_->undo();
            } else if constexpr (std::is_same_v<T, Redo>) {
                engine_->redo();
            } else if (!midi_) { // all others are about MIDI
                send(client, Error{ midi().problem });
            } else {
                midi_->handle(client.id, request);
            }
        },
        request);
}

// The sender already shows what it sent, so it is told only what differs from
// that, even if nothing changed here. The others are told by onChanged.
void Server::set(Client &client, const SetParam &message, qint64 edit)
{
    ownChanges_.clear();
    engine_->set(message.id, message.value, client.id, edit);
    const std::optional<double> stored = engine_->mixer().get(message.id);
    if (!stored) {
        send(client, noControl(message.id));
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

void Server::hold(Client &client, const Hold &message, qint64 edit)
{
    if (engine_->mixer().get(message.id))
        engine_->hold(message.id, message.value, client.id, edit);
    else
        send(client, noControl(message.id));
}

// The sender works out level and pan of the send like the engine does. If the
// cell did not get the gain it asked for it is told both, and a linked strip's
// values always. But another client may have changed the send meanwhile, and then
// the sender's result is not ours. So if the request has a number, which lets the
// sender recognise an outdated answer, it is always told both.
void Server::setCell(Client &client, const SetCell &message, Numbers numbers)
{
    ownChanges_.clear();
    engine_->setCell(message.row, message.ch, message.outCh, message.gain, client.id, numbers.e);
    const Mixer &mixer = engine_->mixer();
    const ParamId level{ Kind::SendLevel, message.row, message.ch, message.outCh / 2 };
    const ParamId pan{ Kind::SendPan, message.row, message.ch, message.outCh / 2 };
    if (!mixer.get(level)) {
        send(client, Error{ QStringLiteral("There is no such cell.") });
        return;
    }

    std::vector<Change> news;
    const double stored = mixer.cell(message.row, message.ch, message.outCh);
    if (numbers.n > 0 || std::abs(stored - message.gain) > kSameGain)
        news = { { level, *mixer.get(level) }, { pan, *mixer.get(pan) } };
    std::copy_if(ownChanges_.begin(), ownChanges_.end(), std::back_inserter(news),
                 [&](const Change &change) { return change.id != level && change.id != pan; });
    if (!news.empty())
        send(client, Changed{ news });
}

// The sender is always told all values that it has set at its own place, because
// only then does it learn that this was refused.
void Server::restoreSend(Client &client, const RestoreSend &message, qint64 edit)
{
    engine_->restoreSend(message.row, message.ch, message.pair, message.state, client.id, edit);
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

// What these change is told to everyone, so the sender needs an answer only if it
// asked for something impossible.
void Server::setRole(Client &client, const SetRole &message)
{
    if (size_t(message.pair) >= engine_->mixer().layout().pairs.size())
        send(client, Error{ QStringLiteral("There is no such output pair.") });
    else
        engine_->setRole(message.pair, message.role);
}

void Server::setTalkInput(Client &client, const SetTalkInput &message)
{
    if (message.ch >= int(engine_->mixer().layout().inputs.size()))
        send(client, Error{ QStringLiteral("There is no such input.") });
    else
        engine_->setTalkInput(message.ch);
}

void Server::setGroupMember(Client &client, const SetGroupMember &message)
{
    if (engine_->name(message.row, message.ch).isEmpty())
        send(client, Error{ QStringLiteral("There is no such channel.") });
    else if (message.row == Row::Output && message.kind != GroupKind::Fader)
        send(client, Error{ QStringLiteral("Outputs can only be in fader groups.") });
    else
        engine_->setGroupMember(message.kind, message.group, message.row, message.ch, message.on);
}

void Server::act(Client &client, const SnapshotAction &message)
{
    switch (message.action) {
    case SnapshotAction::Store:
        if (!engine_->storeSnapshot(message.slot))
            send(client, Error{ QStringLiteral("There is no mix to store.") });
        break;
    case SnapshotAction::Recall:
        if (!engine_->recallSnapshot(message.slot))
            send(client, Error{ QStringLiteral("There is no mix to recall.") });
        break;
    case SnapshotAction::Clear:
        engine_->clearSnapshot(message.slot);
        break;
    case SnapshotAction::Rename: {
        const auto name = [&] { return engine_->snapshots()[size_t(message.slot)].name; };
        const QString before = name();
        engine_->renameSnapshot(message.slot, message.name);
        if (name() == before && before != message.name)
            send(client, snapshots());
        break;
    }
    }
}

// Not for a client that has gone since: nobody would let go again.
void Server::startTalking(Client &client, const SetParam &message)
{
    if (hungUp(*client.socket))
        return;
    engine_->holdTalk(client.id);
    set(client, message, 0); // changes nothing, and tells it if that was refused
}

void Server::letGoOfTalkback(Client &client)
{
    engine_->releaseTalk(client.id);
    if (engine_->mixer().get(kTalkback) == 1.0)
        send(client, Changed{ { { kTalkback, 1.0 } } });
}

bool Server::holdsTalkback(const Client &client) const
{
    return engine_ && engine_->holdsTalk(client.id);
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
        && ((osc_ && osc_->wantsMeters())
            || std::any_of(clients_.begin(), clients_.end(), [](const auto &entry) {
                   return entry.second->meters && entry.second->listens();
               }));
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
    if (osc_ && osc_->wantsMeters())
        osc_->showMeters(meters_);
    else
        updateMeterTimer(); // a program may have become silent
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
    if (holdsTalkback(client))
        engine_->releaseTalk(client.id);
    if (midi_)
        midi_->left(client.id);
    // Waits until the client has read the reason, but not forever.
    client.socket->disconnectFromServer();
    QTimer::singleShot(kCloseMs, client.socket, [socket = client.socket] { socket->abort(); });
}

State Server::state() const
{
    const OscEvent osc = osc_ ? osc_->event() : OscEvent();
    const WebEvent web = web_ ? web_->event() : WebEvent();
    if (!engine_)
        return { .card = { std::nullopt, {}, {}, {}, false }, .layout = {}, .names = {},
                 .values = {}, .warnings = { noCardReason_ }, .g = g_, .snapshots = snapshots(),
                 .midi = midi(), .osc = osc, .web = web };

    const Layout &layout = engine_->mixer().layout();
    State state{ { card_->type(), engine_->speed(), engine_->expansion(), card_->displayName(),
                   engine_->cardPresent() },
                 layout, {}, engine_->mixer().all(), engine_->warnings(), g_,
                 engine_->mixer().roles(), engine_->groups(), snapshots(), history(), midi(), osc, web };
    if (cardSettings_)
        state.cardSettings = cardSettings_->event();
    state.card.outputRms = card_->hasOutputRms();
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

SnapshotsEvent Server::snapshots() const
{
    // Without a card there are only the default names.
    SnapshotsEvent event{ engine_ ? engine_->snapshots() : Snapshots().infos({}) };
    if (engine_) {
        event.active = engine_->activeSnapshot();
        event.modified = engine_->snapshotModified();
    }
    return event;
}

HistoryEvent Server::history() const
{
    return { engine_->canUndo(), engine_->canRedo() };
}

MidiEvent Server::midi() const
{
    return midi_ ? midi_->event() : MidiClients::off();
}

} // namespace hdsp
