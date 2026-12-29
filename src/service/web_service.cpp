// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/web_service.h"

#include "ipc/frame.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QWebSocket>

#include <algorithm>
#include <iterator>
#include <type_traits>
#include <utility>

namespace hdsp {
namespace {

constexpr int kVersion = 1;
constexpr size_t kMaxAllowed = 32;
constexpr int kMaxConnected = 16, kMaxWaiting = 8;
constexpr int kMaxUnanswered = 2; // pings
constexpr quint64 kMaxMessage = 4 * 1024;
constexpr qint64 kReadSize = 64 * 1024;
constexpr qint64 kMaxQueuedForMeters = 8 * 1024;
constexpr qint64 kMaxQueued = 256 * 1024; // then the Server waits, and in the end gives up

bool isGood(const QJsonObject &json)
{
    bool good = false;
    webFromJson(json, &good);
    return good && json[QLatin1String("browsers")].isArray();
}

// "Firefox on Linux, 192.0.2.7", for people to recognise it.
QString nameOf(const QString &agent, const QHostAddress &address)
{
    struct Word {
        const char *in, *name;
    };
    // Many say that they are those further down, too.
    constexpr Word programs[] = { { "Edg", "Edge" }, { "OPR/", "Opera" }, { "SamsungBrowser", "Samsung Internet" },
                                  { "Firefox/", "Firefox" }, { "FxiOS", "Firefox" }, { "Chrome/", "Chrome" },
                                  { "CriOS", "Chrome" }, { "Safari/", "Safari" }, { "", "Browser" } };
    constexpr Word systems[] = { { "iPhone", " on iPhone" }, { "iPad", " on iPad" }, { "Android", " on Android" },
                                 { "Windows", " on Windows" }, { "Mac OS", " on Mac" }, { "Linux", " on Linux" },
                                 { "", "" } };
    const auto find = [&](const auto &words) {
        return QLatin1String(std::find_if(std::begin(words), std::end(words), [&](const Word &word) {
                                 return agent.contains(QLatin1String(word.in));
                             })->name);
    };
    return find(programs) + find(systems) + QStringLiteral(", ") + QHostAddress(address.toIPv4Address()).toString();
}

bool isForBrowsers(Kind kind)
{
    constexpr Kind kinds[] = { Kind::SendLevel, Kind::SendPan, Kind::Mute, Kind::Solo, Kind::OutputLevel,
                               Kind::MuteMaster, Kind::SoloMaster, Kind::Dim, Kind::Mono, Kind::SpeakerB, Kind::Talkback };
    return std::find(std::begin(kinds), std::end(kinds), kind) != std::end(kinds);
}

bool isForBrowsers(const Request &request)
{
    return std::visit(
        []<typename T>(const T &message) {
            if constexpr (std::is_same_v<T, SetParam> || std::is_same_v<T, Hold>)
                return isForBrowsers(message.id.kind);
            else
                return std::is_same_v<T, SetCell> || std::is_same_v<T, SubscribeMeters>
                    || std::is_same_v<T, SnapshotAction> || std::is_same_v<T, Undo> || std::is_same_v<T, Redo>;
        },
        request);
}

// What browsers are told of an event, or nothing.
QByteArray forBrowsers(const QByteArray &payload)
{
    static const QStringList events{ "changed", "name", "status", "error", "roles", "groups", "snapshots", "history" };
    static const QStringList ofState{ "t", "v", "g", "ack", "card", "layout", "names", "values",
                                      "warnings", "roles", "groups", "snapshots", "history" };
    const QJsonObject event = QJsonDocument::fromJson(payload).object();
    const QString type = event[QLatin1String("t")].toString();
    if (events.contains(type))
        return payload;
    if (type != QLatin1String("state"))
        return {};
    QJsonObject state;
    for (const QString &member : ofState)
        state[member] = event[member];
    return QJsonDocument(state).toJson(QJsonDocument::Compact);
}

} // namespace

struct WebService::Browser {
    const int id;
    const QString hash;
    const QString name;
    std::unique_ptr<QWebSocket> socket;
    QString code = {}; // while it waits to be allowed
    std::unique_ptr<QLocalSocket> server = nullptr; // once it is
    FrameReader reader = {};
    bool passing = false; // in fromServer
    int unanswered = 0;   // pings
};

WebService::WebService(const QString &configDir, NetworkChoices choices, WebTimes times)
    : file_(configDir + QStringLiteral("/web.json"), kVersion, isGood), server_(std::move(choices), times.askMs)
{
    if (const auto json = file_.load(&fileProblem_)) {
        settings_ = webFromJson(*json);
        colors_ = webColorsFromJson((*json)[QLatin1String("colors")]).value_or(WebColors());
        for (const QJsonValue &browser : json->value(QLatin1String("browsers")).toArray())
            allowed_.push_back({ ++lastId_, browser[QLatin1String("key")].toString(),
                                 browser[QLatin1String("name")].toString() });
    }
    connect(&server_, &WebServer::connected, this, &WebService::onConnected);
    connect(&server_, &WebServer::stateChanged, this, [this] {
        while (!browsers_.empty()) // what they came by is no more
            drop(*browsers_.back());
        emit changed();
    });
    pingTimer_.setInterval(times.pingMs);
    connect(&pingTimer_, &QTimer::timeout, this, &WebService::ping);
}

WebService::~WebService()
{
    while (!browsers_.empty())
        drop(*browsers_.back());
}

void WebService::start(const QString &socketPath)
{
    socketPath_ = socketPath;
    server_.use(settings_);
}

bool WebService::set(const WebSettings &settings, QString *error)
{
    if (!server_.canUse(settings, settings_, error))
        return false;
    if (settings == settings_)
        return true;
    settings_ = settings;
    save();
    server_.use(settings_);
    emit changed();
    return true;
}

void WebService::save()
{
    QJsonArray browsers;
    for (const Allowed &browser : allowed_)
        browsers.append(QJsonObject{ { QStringLiteral("key"), browser.hash }, { QStringLiteral("name"), browser.name } });
    QJsonObject json = toJson(settings_);
    json[QStringLiteral("browsers")] = browsers;
    if (!colors_.isEmpty())
        json[QStringLiteral("colors")] = toJson(colors_);
    fileProblem_ = file_.save(json) ? QString()
                                    : QStringLiteral("The web interface settings could not be saved.");
}

bool WebService::isAllowed(const QString &hash) const
{
    return std::any_of(allowed_.begin(), allowed_.end(), [&](const Allowed &browser) { return browser.hash == hash; });
}

bool WebService::allow(int id, QString *error)
{
    const auto it = std::find_if(browsers_.begin(), browsers_.end(), [&](const auto &browser) {
        return browser->id == id && !browser->code.isEmpty();
    });
    if (it == browsers_.end()) {
        *error = QStringLiteral("This browser is no longer connected.");
        return false;
    }
    if (allowed_.size() >= kMaxAllowed) {
        *error = QStringLiteral("%1 browsers are allowed already. Remove one first.").arg(kMaxAllowed);
        return false;
    }
    allowed_.push_back({ ++lastId_, (*it)->hash, (*it)->name });
    save();
    for (const auto &browser : browsers_) // all its tabs
        if (browser->hash == allowed_.back().hash && !browser->code.isEmpty())
            join(*browser);
    emit changed();
    return true;
}

void WebService::remove(int id)
{
    std::erase_if(allowed_, [&](const Allowed &browser) { return browser.id == id; });
    save();
    for (size_t i = browsers_.size(); i-- > 0;)
        if (browsers_[i]->server && !isAllowed(browsers_[i]->hash))
            drop(*browsers_[i]);
    emit changed();
}

void WebService::setColors(const WebColors &colors)
{
    if (colors == colors_)
        return;
    colors_ = colors;
    save();
    for (const auto &browser : browsers_)
        sendColors(*browser->socket);
}

void WebService::sendColors(QWebSocket &socket) const
{
    const QJsonObject message{ { QStringLiteral("t"), QStringLiteral("colors") }, { QStringLiteral("colors"), toJson(colors_) } };
    if (!colors_.isEmpty())
        socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

WebEvent WebService::event() const
{
    WebEvent event{ server_.event(), settings_, {}, {} };
    if (event.problem.isEmpty())
        event.problem = fileProblem_;
    for (const Allowed &browser : allowed_)
        event.browsers.push_back({ browser.id, browser.name,
                                   std::any_of(browsers_.begin(), browsers_.end(), [&](const auto &present) {
                                       return present->server && present->hash == browser.hash;
                                   }) });
    for (const auto &browser : browsers_)
        if (!browser->code.isEmpty())
            event.waiting.push_back({ browser->id, browser->name, browser->code });
    return event;
}

void WebService::onConnected(QWebSocket *socket, const QByteArray &key)
{
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex());
    const bool known = isAllowed(hash);
    const auto alike = std::count_if(browsers_.begin(), browsers_.end(),
                                     [&](const auto &other) { return bool(other->server) == known; });
    if (alike >= (known ? kMaxConnected : kMaxWaiting)) {
        socket->sendTextMessage(QStringLiteral(R"({"t":"full"})"));
        connect(socket, &QWebSocket::disconnected, socket, &QObject::deleteLater);
        socket->close();
        return;
    }
    const QString agent = QString::fromUtf8(socket->request().rawHeader("User-Agent"));
    browsers_.emplace_back(new Browser{ ++lastId_, hash, nameOf(agent, socket->peerAddress()),
                                        std::unique_ptr<QWebSocket>(socket) });
    Browser &browser = *browsers_.back();
    socket->setMaxAllowedIncomingFrameSize(kMaxMessage);
    socket->setMaxAllowedIncomingMessageSize(kMaxMessage);
    connect(socket, &QWebSocket::disconnected, this, [this, &browser] {
        drop(browser);
        emit changed();
    });
    connect(socket, &QWebSocket::pong, this, [&browser] { browser.unanswered = 0; });
    connect(socket, &QWebSocket::textMessageReceived, this,
            [this, &browser](const QString &message) { fromBrowser(browser, message); });
    connect(socket, &QWebSocket::bytesWritten, this, [this, &browser] { fromServer(browser); });
    if (!pingTimer_.isActive())
        pingTimer_.start();

    sendColors(*socket);
    if (known) {
        join(browser);
    } else {
        const auto isTaken = [&](const QString &code) {
            return std::any_of(browsers_.begin(), browsers_.end(), [&](const auto &other) { return other->code == code; });
        };
        QString code;
        do
            code = QString::number(QRandomGenerator::system()->bounded(1000, 10'000));
        while (isTaken(code));
        browser.code = code;
        socket->sendTextMessage(QStringLiteral(R"({"t":"wait","code":"%1"})").arg(code));
    }
    emit changed();
}

void WebService::join(Browser &browser)
{
    browser.code.clear();
    browser.server = std::make_unique<QLocalSocket>();
    QLocalSocket *const server = browser.server.get();
    server->setReadBufferSize(kReadSize);
    connect(server, &QLocalSocket::readyRead, this, [this, &browser] { fromServer(browser); });
    // The page comes back by itself.
    connect(server, &QLocalSocket::disconnected, browser.socket.get(), &QWebSocket::abort, Qt::QueuedConnection);
    connect(server, &QLocalSocket::errorOccurred, browser.socket.get(), &QWebSocket::abort, Qt::QueuedConnection);
    server->connectToServer(socketPath_);
    server->write(encodeFrame(FrameType::Json, buildRequest(Hello{})));
}

void WebService::fromServer(Browser &browser)
{
    if (!browser.server || browser.passing) // sending can call it
        return;
    browser.passing = true;
    QWebSocket &socket = *browser.socket;
    while (socket.bytesToWrite() <= kMaxQueued) {
        const std::optional<Frame> frame = browser.reader.next();
        if (!frame) {
            const QByteArray data = browser.server->read(kReadSize);
            if (data.isEmpty())
                break;
            browser.reader.append(data);
        } else if (frame->type == quint8(FrameType::Meters)) {
            if (socket.bytesToWrite() <= kMaxQueuedForMeters)
                socket.sendBinaryMessage(frame->payload);
        } else if (const QByteArray event = forBrowsers(frame->payload); !event.isEmpty()) {
            socket.sendTextMessage(QString::fromUtf8(event));
        }
    }
    browser.passing = false;
}

void WebService::fromBrowser(Browser &browser, const QString &message)
{
    const QByteArray payload = message.toUtf8();
    Numbers numbers;
    QString error;
    const std::optional<Request> request = parseRequest(payload, &numbers, &error);
    // Our page says nothing else. This also lets go of talkback.
    if (!browser.server || !request || !isForBrowsers(*request) || browser.server->bytesToWrite() > kMaxQueued)
        browser.socket->abort();
    else
        browser.server->write(encodeFrame(FrameType::Json, payload));
}

// Some leave without a word: out of reach, or asleep.
void WebService::ping()
{
    std::vector<QWebSocket *> silent;
    for (const auto &browser : browsers_) {
        if (++browser->unanswered > kMaxUnanswered)
            silent.push_back(browser->socket.get());
        else
            browser->socket->ping();
    }
    for (QWebSocket *socket : silent)
        socket->abort();
}

void WebService::drop(Browser &browser)
{
    // Either socket may be what is calling us.
    QWebSocket *const socket = browser.socket.release();
    socket->disconnect(this);
    socket->abort();
    socket->deleteLater();
    if (QLocalSocket *const server = browser.server.release()) {
        server->disconnect();
        server->abort();
        server->deleteLater();
    }
    std::erase_if(browsers_, [&](const auto &other) { return other.get() == &browser; });
    if (browsers_.empty())
        pingTimer_.stop();
}

} // namespace hdsp
