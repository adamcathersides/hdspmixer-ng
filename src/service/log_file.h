// SPDX-License-Identifier: GPL-2.0-or-later
// The service's log, if it is not the journal: a file that takes the place of
// standard output and standard error, with all that libraries print.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

namespace hdsp {

class LogFile : public QObject {
    Q_OBJECT
public:
    // A file that is larger than this makes way for a new one, and stays as
    // <path>.old until the next time.
    explicit LogFile(const QString &path, qint64 maxSize = 256 * 1024);

    // False if the file cannot be written; then everything stays as it was.
    bool open();
    // Looks at the size. Happens by itself every minute.
    void check();

private:
    const QString path_;
    const qint64 maxSize_;
    QTimer timer_;
};

} // namespace hdsp
