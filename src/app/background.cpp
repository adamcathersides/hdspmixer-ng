// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/background.h"

#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QLocalSocket>
#include <QTimer>

namespace hdsp {
namespace {

constexpr int kLongest = 4096; // of a token
constexpr int kPatienceMs = 2000;
const QByteArray kAnswer = "shown\n";

} // namespace

Background::Background(const QString &socket)
    : socket_(socket)
{
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server_, &QLocalServer::newConnection, this, &Background::hear);
}

Background::~Background()
{
    server_.close();
}

bool Background::call(const QString &socket, const QByteArray &token, int limitMs)
{
    const QDeadlineTimer limit(limitMs);
    QLocalSocket other;
    other.connectToServer(socket);
    if (!other.waitForConnected(limitMs))
        return false;
    other.write((token.contains('\n') || token.size() >= kLongest ? QByteArray() : token) + '\n');
    // One that hangs does not answer.
    while (!other.canReadLine())
        if (!other.waitForReadyRead(int(limit.remainingTime())))
            return false;
    return other.readLine() == kAnswer;
}

void Background::setOn(bool on)
{
    if (on == on_)
        return;
    on_ = on;
    QGuiApplication::setQuitOnLastWindowClosed(!on);
    if (on)
        listen();
    else
        server_.close();
    emit onChanged();
}

void Background::listen()
{
    // Another window's stays its own: listen would take it over.
    QLocalSocket other;
    other.connectToServer(socket_);
    if (!other.waitForConnected(200))
        server_.listen(socket_); // also over one left by a crash
}

void Background::hear()
{
    while (QLocalSocket *const caller = server_.nextPendingConnection()) {
        connect(caller, &QLocalSocket::disconnected, caller, &QObject::deleteLater);
        QTimer::singleShot(kPatienceMs, caller, &QLocalSocket::abort);
        caller->setReadBufferSize(kLongest + 1);
        const auto read = [this, caller] {
            if (!caller->canReadLine())
                return;
            const QByteArray token = caller->readLine().trimmed();
            caller->write(kAnswer);
            caller->disconnectFromServer();
            if (!token.isEmpty())
                qputenv("XDG_ACTIVATION_TOKEN", token); // where Qt looks for it
            emit called();
        };
        connect(caller, &QLocalSocket::readyRead, this, read);
        read(); // it may be there already
    }
}

} // namespace hdsp
