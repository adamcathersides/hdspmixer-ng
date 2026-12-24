// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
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

// The same for an array.
template<typename Test>
bool isArrayOf(const QJsonValue &value, Test test)
{
    if (value.isUndefined())
        return true;
    if (!value.isArray())
        return false;
    const QJsonArray array = value.toArray();
    return std::all_of(array.begin(), array.end(), test);
}

bool isText(const QJsonValue &value)
{
    return value.isString();
}

bool isLevel(const QJsonValue &value)
{
    return value.isDouble() && std::isfinite(value.toDouble());
}

bool isMixes(const QJsonValue &speeds)
{
    return isObjectOf(speeds, [](const QJsonValue &speed) { return isObjectOf(speed, isLevel); });
}

bool isGroups(const QJsonValue &groups)
{
    return isArrayOf(groups, [](const QJsonValue &group) { return isArrayOf(group, isText); });
}

bool isSnapshot(const QJsonValue &snapshot)
{
    const QJsonValue name = snapshot[QLatin1String("name")];
    return snapshot.isObject() && (name.isUndefined() || isText(name))
        && isMixes(snapshot[QLatin1String("speeds")]);
}

// Only the types: which paths and values make sense is the mixer's business.
bool isGood(const QJsonObject &state)
{
    const QJsonValue version = state[QLatin1String("version")];
    return version.isDouble() && version.toDouble() == kVersion
        && isObjectOf(state[QLatin1String("names")], isText)
        && isObjectOf(state[QLatin1String("roles")], isText)
        && isObjectOf(state[QLatin1String("monitor")], isLevel)
        && isObjectOf(state[QLatin1String("groups")], isGroups)
        && isArrayOf(state[QLatin1String("snapshots")], isSnapshot)
        && isMixes(state[QLatin1String("speeds")]);
}

std::optional<QByteArray> readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray data = file.readAll();
    return file.error() == QFile::NoError ? std::optional(data) : std::nullopt;
}

QString badName(const QString &file)
{
    return file + QLatin1String(".bad");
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

std::optional<QJsonObject> Store::load(const QString &cardIdentity, QString *warning)
{
    const QString file = path(cardIdentity);
    if (!QFile::exists(file))
        return std::nullopt;
    if (const std::optional<QByteArray> data = readFile(file)) {
        const QJsonDocument document = QJsonDocument::fromJson(*data);
        if (document.isObject() && isGood(document.object()))
            return document.object();
    }

    const bool kept = keepBad(file);
    if (warning)
        *warning = QStringLiteral("The saved mix could not be read, so the card's current "
                                  "gains are used. ")
            + (kept ? QStringLiteral("The file is %1.").arg(badName(file))
                    : QStringLiteral("Nothing is saved until the file %1 can be renamed to %2.")
                          .arg(file, badName(file)));
    return std::nullopt;
}

bool Store::keepBad(const QString &file)
{
    QFile::remove(badName(file)); // rename does not replace
    if (QFile::exists(file) && !QFile::rename(file, badName(file))) {
        bad_.insert(file);
        return false;
    }
    bad_.remove(file);
    return true;
}

bool Store::save(const QString &cardIdentity, const QJsonObject &state)
{
    const QString file = path(cardIdentity);
    if (bad_.contains(file) && !keepBad(file))
        return false;
    QJsonObject versioned = state;
    versioned[QLatin1String("version")] = kVersion;
    return QDir().mkpath(dir_) && writeFile(file, QJsonDocument(versioned).toJson());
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
