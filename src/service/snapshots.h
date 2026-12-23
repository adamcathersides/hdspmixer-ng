// SPDX-License-Identifier: GPL-2.0-or-later
// The snapshots: eight slots, each with a name and a mix for one or more speeds.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <array>
#include <optional>

namespace hdsp {

struct SnapshotInfo {
    QString name;
    bool filled; // has a mix for the present speed
    bool operator==(const SnapshotInfo &) const = default;
};

// Mixes are as in the file: values by path. Slots that do not exist are ignored.
class Snapshots {
public:
    static constexpr int kSlots = 8;

    // [{"name":"Tracking","speeds":{"single":{"<path>":value}}}, ...], with {} for
    // an unused slot
    void load(const QJsonArray &);
    QJsonArray toJson() const; // empty if no slot is used

    std::array<SnapshotInfo, kSlots> infos(const QString &speed) const;
    std::optional<QJsonObject> mix(int slot, const QString &speed) const;

    // These return whether anything changed.
    bool store(int slot, const QString &speed, const QJsonObject &mix); // makes it active
    bool rename(int slot, const QString &); // empty restores the default name
    bool clear(int slot);                   // the mixes of all speeds, and the name

    int active() const { return active_; } // last stored or recalled, -1 for none
    bool modified() const { return modified_; }
    void setActive(int slot);
    bool setModified(); // the mix has changed; true if that is news

private:
    struct Slot {
        QString name; // empty for the default
        QJsonObject speeds;
    };
    static bool exists(int slot) { return slot >= 0 && slot < kSlots; }

    std::array<Slot, kSlots> slots_;
    int active_ = -1;
    bool modified_ = false; // never without an active one
};

} // namespace hdsp
