// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/snapshots.h"

#include "ipc/messages.h"

#include <utility>

namespace hdsp {
namespace {

const QString kName = QStringLiteral("name");
const QString kSpeeds = QStringLiteral("speeds");

QString defaultName(int slot)
{
    return QStringLiteral("Snapshot %1").arg(slot + 1);
}

} // namespace

void Snapshots::load(const QJsonArray &json)
{
    for (int slot = 0; slot < kSlots; ++slot) {
        const QJsonObject saved = json.at(slot).toObject();
        slots_[size_t(slot)].speeds = saved[kSpeeds].toObject();
        rename(slot, saved[kName].toString());
    }
}

QJsonArray Snapshots::toJson() const
{
    QJsonArray json;
    bool any = false;
    for (const Slot &slot : slots_) {
        QJsonObject saved;
        if (!slot.name.isEmpty())
            saved[kName] = slot.name;
        if (!slot.speeds.isEmpty())
            saved[kSpeeds] = slot.speeds;
        any |= !saved.isEmpty();
        json.append(saved);
    }
    return any ? json : QJsonArray();
}

std::array<SnapshotInfo, Snapshots::kSlots> Snapshots::infos(const QString &speed) const
{
    std::array<SnapshotInfo, kSlots> infos;
    for (int slot = 0; slot < kSlots; ++slot) {
        const Slot &from = slots_[size_t(slot)];
        infos[size_t(slot)] = { from.name.isEmpty() ? defaultName(slot) : from.name,
                                from.speeds.contains(speed) };
    }
    return infos;
}

std::optional<QJsonObject> Snapshots::mix(int slot, const QString &speed) const
{
    if (!exists(slot) || !slots_[size_t(slot)].speeds.contains(speed))
        return std::nullopt;
    return slots_[size_t(slot)].speeds[speed].toObject();
}

bool Snapshots::store(int slot, const QString &speed, const QJsonObject &mix)
{
    if (!exists(slot))
        return false;
    slots_[size_t(slot)].speeds[speed] = mix;
    setActive(slot);
    return true;
}

bool Snapshots::rename(int slot, const QString &name)
{
    if (!exists(slot))
        return false;
    QString cleaned = cleanName(name);
    if (cleaned == defaultName(slot))
        cleaned.clear();
    return std::exchange(slots_[size_t(slot)].name, cleaned) != cleaned;
}

bool Snapshots::clear(int slot)
{
    if (!exists(slot))
        return false;
    Slot &cleared = slots_[size_t(slot)];
    if (cleared.name.isEmpty() && cleared.speeds.isEmpty())
        return false;
    cleared = {};
    if (slot == active_)
        setActive(-1);
    return true;
}

void Snapshots::setActive(int slot)
{
    active_ = slot;
    modified_ = false;
}

bool Snapshots::setModified()
{
    return active_ >= 0 && !std::exchange(modified_, true);
}

} // namespace hdsp
