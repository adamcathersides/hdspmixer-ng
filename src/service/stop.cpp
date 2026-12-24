// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/stop.h"

#include <QFile>
#include <QScopeGuard>

#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstring>

namespace hdsp {
namespace {

constexpr int kPatienceMs = 5000;

} // namespace

// A signal instead of a request, because this is most needed for a service that
// speaks another version of the protocol, or has stopped listening.
bool stopService(const QString &socketPath, QString *message)
{
    const auto fail = [&](const QString &reason) {
        *message = QStringLiteral("Cannot stop the service on %1: %2").arg(socketPath, reason);
        return false;
    };
    const auto failed = [&] { return fail(QString::fromLocal8Bit(std::strerror(errno))); };

    const QByteArray path = QFile::encodeName(socketPath);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (size_t(path.size()) >= sizeof address.sun_path) {
        errno = ENAMETOOLONG;
        return failed();
    }
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return failed();
    const auto closeSocket = qScopeGuard([fd] { ::close(fd); });
    if (::connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {
        if (errno == EAGAIN) // it listens, but its queue is full
            return fail(QStringLiteral("it is busy and did not answer. Try again in a moment."));
        if (errno != ENOENT && errno != ECONNREFUSED)
            return failed();
        *message = QStringLiteral("No mixer service is running on %1.").arg(socketPath);
        return true;
    }

    ucred peer{};
    socklen_t size = sizeof peer;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0)
        return failed();
    // Stays with this process, even if the number is used again.
    const int process = int(::syscall(SYS_pidfd_open, peer.pid, 0));
    if (process < 0)
        return failed();
    const auto closeProcess = qScopeGuard([process] { ::close(process); });
    QFile name(QStringLiteral("/proc/%1/comm").arg(peer.pid));
    if (!name.open(QIODevice::ReadOnly) || name.readAll().trimmed() != "hdspmixerd")
        return fail(QStringLiteral("what listens there is not a mixer service."));
    if (::syscall(SYS_pidfd_send_signal, process, SIGTERM, nullptr, 0) != 0)
        return failed();

    pollfd ended{ process, POLLIN, 0 };
    if (::poll(&ended, 1, kPatienceMs) != 1)
        return fail(QStringLiteral("it does not react. Its process is %1.").arg(peer.pid));
    *message = QStringLiteral("The mixer service has stopped.");
    return true;
}

} // namespace hdsp
