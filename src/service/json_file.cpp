// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/json_file.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

#include <utility>

namespace hdsp {
namespace {

// Also a link that leads nowhere
bool isThere(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

} // namespace

QString freeBadName(const QString &path)
{
    const QString first = path + QLatin1String(".bad");
    QString name = first;
    for (int n = 2; isThere(name); ++n)
        name = first + QLatin1Char('.') + QString::number(n);
    return name;
}

JsonFile::JsonFile(QString path, int version, std::function<bool(const QJsonObject &)> good)
    : path_(std::move(path)), version_(version), good_(std::move(good))
{
}

std::optional<QJsonObject> JsonFile::load(QString *warning)
{
    looked_ = true;
    bad_ = false;
    if (!isThere(path_))
        return std::nullopt;
    QFile file(path_);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray data = file.readAll();
        const QJsonObject object = QJsonDocument::fromJson(data).object();
        const QJsonValue version = object[QLatin1String("version")];
        if (file.error() == QFile::NoError && version.isDouble() && version.toDouble() == version_
            && good_(object))
            return object;
        file.close();
    }

    bad_ = true;
    QString name;
    const bool kept = keepBad(&name);
    if (warning)
        *warning = kept
            ? QStringLiteral("The file %1 could not be read and was renamed to %2.").arg(path_, name)
            : QStringLiteral("The file %1 could not be read. Nothing is saved there until it can be "
                             "renamed to %2.").arg(path_, name);
    return std::nullopt;
}

bool JsonFile::keepBad(QString *name)
{
    if (!isThere(path_)) // somebody has done it
        bad_ = false;
    const QString free = freeBadName(path_);
    if (name)
        *name = free;
    if (bad_ && QFile::rename(path_, free)) // does not replace
        bad_ = false;
    return !bad_;
}

bool JsonFile::save(QJsonObject object)
{
    if (!looked_)
        load(nullptr);
    if (bad_ && !keepBad())
        return false;
    object[QLatin1String("version")] = version_;
    const QByteArray data = QJsonDocument(object).toJson();
    if (!QDir().mkpath(QFileInfo(path_).path()))
        return false;
    QSaveFile file(path_);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

} // namespace hdsp
