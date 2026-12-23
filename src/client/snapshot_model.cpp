// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/snapshot_model.h"

#include <utility>

namespace hdsp {

int SnapshotModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : kSnapshotSlots;
}

QVariant SnapshotModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= kSnapshotSlots)
        return {};
    return value(index.row(), role == Qt::DisplayRole ? int(NameRole) : role);
}

QVariant SnapshotModel::value(int slot, int role) const
{
    const SnapshotEntry &entry = snapshots_.entries[size_t(slot)];
    switch (role) {
    case NameRole: return entry.name;
    case FilledRole: return entry.filled;
    case ActiveRole: return slot == snapshots_.active;
    case ModifiedRole: return slot == snapshots_.active && snapshots_.modified;
    }
    return {};
}

QHash<int, QByteArray> SnapshotModel::roleNames() const
{
    return { { NameRole, "name" },
             { FilledRole, "filled" },
             { ActiveRole, "active" },
             { ModifiedRole, "modified" } };
}

void SnapshotModel::set(const SnapshotsEvent &snapshots)
{
    SnapshotModel before;
    before.snapshots_ = std::exchange(snapshots_, snapshots);
    for (int slot = 0; slot < kSnapshotSlots; ++slot) {
        QList<int> roles;
        for (int role : { NameRole, FilledRole, ActiveRole, ModifiedRole })
            if (before.value(slot, role) != value(slot, role))
                roles.append(role);
        if (!roles.isEmpty())
            emit dataChanged(index(slot), index(slot), roles);
    }
}

} // namespace hdsp
