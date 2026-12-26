// SPDX-License-Identifier: GPL-2.0-or-later
// A file with one JSON object and its version. It is replaced as a whole or not at
// all, and one that cannot be used is kept beside it.
#pragma once

#include <QJsonObject>
#include <QString>

#include <functional>
#include <optional>

namespace hdsp {

// <path>.bad, or .bad.2, .bad.3 and so on: the first that is free
QString freeBadName(const QString &path);

// One of these per file: two would not know of each other's changes.
class JsonFile {
public:
    // good says whether an object of this version makes sense.
    JsonFile(QString path, int version, std::function<bool(const QJsonObject &)> good);

    // nullopt without a warning if there is no file. One that cannot be read, is of
    // another version or not good is renamed to <path>.bad, or .bad.2, .bad.3 and
    // so on, with a warning. warning may be null, and is left alone if there is none.
    std::optional<QJsonObject> load(QString *warning);
    // Adds the version. The old file stays intact if this fails. It fails as long as
    // there is a bad file that cannot be renamed.
    bool save(QJsonObject);

    const QString &path() const { return path_; }

private:
    bool keepBad(QString *name = nullptr); // true once it is out of the way

    const QString path_;
    const int version_;
    const std::function<bool(const QJsonObject &)> good_;
    bool looked_ = false; // at what was there
    bool bad_ = false;    // it is still in its place
};

} // namespace hdsp
