// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/log_file.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>

namespace hdsp {

using namespace std::chrono_literals;

LogFile::LogFile(const QString &path, qint64 maxSize)
    : path_(path), maxSize_(maxSize)
{
    timer_.setInterval(1min);
    connect(&timer_, &QTimer::timeout, this, &LogFile::check);
}

bool LogFile::open()
{
    QDir().mkpath(QFileInfo(path_).path());
    const int fd = ::open(QFile::encodeName(path_).constData(),
                          O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    std::fflush(stdout);
    ::dup2(fd, STDOUT_FILENO);
    ::dup2(fd, STDERR_FILENO);
    ::close(fd);
    if (!timer_.isActive()) {
        timer_.start();
        check(); // it may be full from before
    }
    return true;
}

void LogFile::check()
{
    struct stat info{};
    if (::fstat(STDERR_FILENO, &info) != 0 || info.st_size <= maxSize_)
        return;
    const QByteArray path = QFile::encodeName(path_);
    if (::rename(path.constData(), (path + ".old").constData()) == 0)
        open();
}

} // namespace hdsp
