// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/web_server.h"

#include <QFile>
#include <QMap>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTcpSocket>
#include <QTimer>
#include <QWebSocket>

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

namespace hdsp {
namespace {

constexpr qsizetype kMaxHead = 8 * 1024;
constexpr size_t kMaxAsking = 32;
constexpr int kLookMs = 3000;
constexpr int kSendBuffer = 32 * 1024; // more would only make the meters late
constexpr int kKeySeconds = 400 * 24 * 3600; // the longest that browsers keep it

struct Page {
    const char *path, *file, *type;
};
constexpr Page kPages[] = {
    { "/", "src/web/index.html", "text/html; charset=utf-8" },
    { "/mixer.css", "src/web/mixer.css", "text/css; charset=utf-8" },
    { "/themes.js", "src/web/themes.js", "text/javascript; charset=utf-8" },
    { "/mixer.js", "src/web/mixer.js", "text/javascript; charset=utf-8" },
    { "/menus.js", "src/web/menus.js", "text/javascript; charset=utf-8" },
    { "/pages.js", "src/web/pages.js", "text/javascript; charset=utf-8" },
    { "/font.ttf", "src/app/fonts/BarlowSemiCondensed-Medium.ttf", "font/ttf" },
    { "/icon.svg", "data/hdspmixerng.svg", "image/svg+xml" },
};

struct Head {
    QByteArray method, path;
    QMap<QByteArray, QByteArray> fields; // by names in lower case
};

// Nothing if it makes no sense, or has a field twice.
std::optional<Head> parse(const QByteArray &text)
{
    const QList<QByteArray> lines = text.split('\n');
    const QList<QByteArray> request = lines.first().trimmed().split(' ');
    if (request.size() != 3 || !request[2].startsWith("HTTP/1."))
        return std::nullopt;
    Head head{ request[0], request[1], {} };
    for (const QByteArray &line : lines.sliced(1)) {
        const qsizetype colon = line.indexOf(':');
        const QByteArray name = line.left(colon).toLower();
        if (colon <= 0 || head.fields.contains(name))
            return std::nullopt;
        head.fields[name] = line.mid(colon + 1).trimmed();
    }
    return head;
}

QByteArray keyIn(const QByteArray &cookies)
{
    static const QRegularExpression pattern(QStringLiteral("(?:^|; ?)hdspmixer=([0-9a-f]{32})(?:;|$)"));
    return pattern.match(QString::fromLatin1(cookies)).captured(1).toLatin1();
}

QByteArray newKey()
{
    quint32 random[4];
    QRandomGenerator::system()->fillRange(random);
    return QByteArray(reinterpret_cast<const char *>(random), sizeof random).toHex();
}

void answer(QTcpSocket *socket, const char *status, const QByteArray &fields, const QByteArray &body)
{
    socket->write("HTTP/1.1 " + QByteArray(status) + "\r\n" + fields
                  + "Content-Length: " + QByteArray::number(body.size())
                  + "\r\nCache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n" + body);
    socket->disconnectFromHost(); // once it is written
}

void refuse(QTcpSocket *socket, const char *status, const QByteArray &reason)
{
    answer(socket, status, "Content-Type: text/plain; charset=utf-8\r\n", reason + '\n');
}

} // namespace

WebServer::WebServer(NetworkChoices choices, int askMs)
    : NetworkSocket(std::move(choices), kLookMs), askMs_(askMs), webSockets_({}, QWebSocketServer::NonSecureMode)
{
    connect(&server_, &QTcpServer::newConnection, this, &WebServer::onConnection);
    connect(&webSockets_, &QWebSocketServer::newConnection, this, [this] {
        while (QWebSocket *socket = webSockets_.nextPendingConnection())
            emit connected(socket, keyIn(socket->request().rawHeader("Cookie")));
    });
}

WebServer::~WebServer()
{
    close();
}

quint16 WebServer::open(const NetworkChoice &choice, quint16 port, QAbstractSocket::SocketError *reason, QString *error)
{
    if (server_.listen(choice.address, port))
        return server_.serverPort();
    *reason = server_.serverError();
    *error = server_.errorString();
    return 0;
}

void WebServer::close()
{
    server_.close();
    for (QTcpSocket *socket : std::exchange(asking_, {})) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
}

void WebServer::onConnection()
{
    while (QTcpSocket *socket = server_.nextPendingConnection()) {
        // Linux takes connections to our address from any interface.
        if (asking_.size() >= kMaxAsking || !inNetwork(QHostAddress(socket->peerAddress().toIPv4Address()))) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        asking_.insert(socket);
        socket->setReadBufferSize(kMaxHead + 1);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            asking_.erase(socket);
            socket->deleteLater();
        });
        QTimer::singleShot(askMs_, socket, [this, socket] {
            if (asking_.contains(socket))
                socket->abort();
        });
        if (socket->bytesAvailable() > 0)
            read(socket);
    }
}

void WebServer::read(QTcpSocket *socket)
{
    const QByteArray data = socket->peek(kMaxHead + 1);
    const qsizetype end = data.indexOf("\r\n\r\n");
    if (end < 0) {
        if (data.size() > kMaxHead)
            socket->abort();
        return;
    }
    disconnect(socket, &QTcpSocket::readyRead, this, nullptr);
    const std::optional<Head> parsed = parse(data.left(end));
    const Head head = parsed.value_or(Head());
    const QByteArray host = head.fields.value("host").toLower();
    const QByteArray key = keyIn(head.fields.value("cookie"));
    const bool isSocket = head.path == "/socket";
    if (isSocket && isOurs(host) && !key.isEmpty() && head.fields.value("origin").toLower() == "http://" + host) {
        handOver(socket);
        return;
    }

    socket->readAll(); // closing with something unread would cut off the answer
    const auto page = std::find_if(std::begin(kPages), std::end(kPages),
                                   [&](const Page &page) { return head.path == page.path; });
    if (!parsed) {
        refuse(socket, "400 Bad Request", "The request cannot be understood.");
    } else if (isSocket || !isOurs(host)) { // perhaps another website
        refuse(socket, "403 Forbidden", "Open the address that the settings of the mixer window show.");
    } else if (head.method != "GET") {
        refuse(socket, "405 Method Not Allowed", "Only GET is possible.");
    } else if (page == std::end(kPages)) {
        refuse(socket, "404 Not Found", "There is no such page.");
    } else {
        QFile file(QStringLiteral(":/web/") + QLatin1String(page->file));
        if (!file.open(QIODevice::ReadOnly))
            qFatal("%s is missing.", page->file);
        // Some browsers do not count WebSockets as 'self'.
        QByteArray fields = "Content-Type: " + QByteArray(page->type)
            + "\r\nContent-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; "
              "img-src 'self'; connect-src 'self' ws://" + host
            + "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\nReferrer-Policy: no-referrer\r\n";
        // Lax, not Strict: else a link from elsewhere would lead to a new key. It does not
        // help other websites: see the origin above.
        if (head.path == "/")
            fields += "Set-Cookie: hdspmixer=" + (key.isEmpty() ? newKey() : key) + "; Max-Age="
                + QByteArray::number(kKeySeconds) + "; Path=/; HttpOnly; SameSite=Lax\r\n";
        answer(socket, "200 OK", fields, file.readAll());
    }
}

// With the request still in it.
void WebServer::handOver(QTcpSocket *socket)
{
    asking_.erase(socket);
    socket->disconnect(this);
    socket->setReadBufferSize(0);
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    socket->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, kSendBuffer);
    // The QWebSocket uses it, but does not delete it, and is gone soon after this.
    connect(socket, &QTcpSocket::disconnected, socket,
            [socket] { QTimer::singleShot(kLookMs, socket, &QObject::deleteLater); });
    webSockets_.handleConnection(socket);
}

// Another website whose name leads to our address still has that name here.
bool WebServer::isOurs(const QByteArray &host) const
{
    const QByteArray port = ':' + QByteArray::number(this->port());
    if (!host.endsWith(port))
        return false;
    const QByteArray name = host.chopped(port.size());
    const QByteArray machine = QSysInfo::machineHostName().toLower().toUtf8();
    return name == address().toString().toLatin1() || (name == "localhost" && address().isLoopback())
        || (!machine.isEmpty() && (name == machine || name == machine + ".local"));
}

} // namespace hdsp
