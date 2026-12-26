// SPDX-License-Identifier: GPL-2.0-or-later
// Keeps one JSON file per card:
// {"version":1,"names":{"<row>/<channel id>":"Vox"},"speeds":{"single":{"<path>":value}},
//  "roles":{"main":"output/<channel id>","talkInput":"input/<channel id>"},
//  "monitor":{"<path>":value},
//  "groups":{"fader":[["<row>/<channel id>"],[],[],[]],"mute":[...],"solo":[...]},
//  "snapshots":[{"name":"Tracking","speeds":{"single":{"<path>":value}}},{},...]}
// A speed may also have "noSpeakerB":1. All but the version is optional.
#pragma once

#include <QJsonObject>
#include <QSet>
#include <QString>

#include <optional>

namespace hdsp {

class Store {
public:
    explicit Store(QString dir);

    // $XDG_CONFIG_HOME/hdspmixer-ng, or hdspmixer-ng-sim
    static QString defaultDir(bool simulated = false);

    // nullopt without a warning if there is no file. A file that is damaged or
    // of another version is renamed to <file>.bad, or .bad.2 and so on, with a
    // warning. If that fails, save tries again, and fails as well until it has worked.
    std::optional<QJsonObject> load(const QString &cardIdentity, QString *warning);
    // Adds the version. The old file stays intact if this fails.
    bool save(const QString &cardIdentity, const QJsonObject &);
    // Copies the card's file to <file>.prev, or .prev.2, .prev.3 and so on if
    // there are earlier copies, unless the newest of them is the same. True if
    // nothing is left to keep, also when there is no file.
    bool keepPrevious(const QString &cardIdentity) const;

    // Safe as a file name, and different for every identity.
    QString path(const QString &cardIdentity) const;

private:
    bool keepBad(const QString &file, const QString &badName); // true once it is out of the way

    QString dir_;
    QSet<QString> bad_; // files that are still in their place
};

} // namespace hdsp
