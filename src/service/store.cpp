// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

constexpr int kVersion = 1;

// Whether an optional member is an object whose values all pass the test.
template<typename Test>
bool isObjectOf(const QJsonValue &value, Test test)
{
    if (value.isUndefined())
        return true;
    if (!value.isObject())
        return false;
    const QJsonObject object = value.toObject();
    return std::all_of(object.begin(), object.end(), test);
}

bool isLevel(const QJsonValue &value)
{
    return value.isDouble() && std::isfinite(value.toDouble());
}

// Only the types: which paths and values make sense is the mixer's business.
bool isGood(const QJsonObject &state)
{
    const QJsonValue version = state[QLatin1String("version")];
    return version.isDouble() && version.toDouble() == kVersion
        && isObjectOf(state[QLatin1String("names")],
                      [](const QJsonValue &name) { return name.isString(); })
        && isObjectOf(state[QLatin1String("speeds")], [](const QJsonValue &speed) {
               return speed.isObject() && isObjectOf(speed, isLevel);
           });
}

std::optional<QByteArray> readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray data = file.readAll();
    return file.error() == QFile::NoError ? std::optional(data) : std::nullopt;
}

// Leaves the target as it was if anything fails.
bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

} // namespace

Store::Store(QString dir)
    : dir_(std::move(dir))
{
}

QString Store::defaultDir(bool simulated)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QLatin1String(simulated ? "/hdspmixer-ng-sim" : "/hdspmixer-ng");
}

QString Store::path(const QString &cardIdentity) const
{
    // The readable part may be the same for two cards; the hash is not.
    QString name;
    for (const QChar c : cardIdentity.left(80)) {
        const bool plain = c.unicode() < 128 && c.isLetterOrNumber();
        name += plain ? c : QLatin1Char('-');
    }
    const QByteArray hash =
        QCryptographicHash::hash(cardIdentity.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("%1/%2-%3.json").arg(dir_, name, QString::fromLatin1(hash.left(12)));
}

std::optional<QJsonObject> Store::load(const QString &cardIdentity, QString *warning) const
{
    const QString file = path(cardIdentity);
    if (!QFile::exists(file))
        return std::nullopt;
    if (const std::optional<QByteArray> data = readFile(file)) {
        const QJsonDocument document = QJsonDocument::fromJson(*data);
        if (document.isObject() && isGood(document.object()))
            return document.object();
    }

    const QString bad = file + QLatin1String(".bad");
    QFile::remove(bad); // rename does not replace
    const bool kept = QFile::rename(file, bad);
    if (warning)
        *warning = QStringLiteral("The saved mix could not be read, so the card's current "
                                  "gains are used. The file is %1.").arg(kept ? bad : file);
    return std::nullopt;
}

bool Store::save(const QString &cardIdentity, const QJsonObject &state) const
{
    QJsonObject versioned = state;
    versioned[QLatin1String("version")] = kVersion;
    return QDir().mkpath(dir_) && writeFile(path(cardIdentity), QJsonDocument(versioned).toJson());
}

bool Store::keepPrevious(const QString &cardIdentity) const
{
    const QString file = path(cardIdentity);
    if (!QFile::exists(file))
        return true;
    const std::optional<QByteArray> data = readFile(file);
    if (!data)
        return false;

    const QString first = file + QLatin1String(".prev");
    QString newest, next = first;
    for (int n = 2; QFile::exists(next); ++n) {
        newest = next;
        next = first + QLatin1Char('.') + QString::number(n);
    }
    if (!newest.isEmpty() && readFile(newest) == data)
        return true;
    return writeFile(next, *data);
}

} // namespace hdsp
