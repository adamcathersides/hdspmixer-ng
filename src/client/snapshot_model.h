// SPDX-License-Identifier: GPL-2.0-or-later
// The snapshots' slots as a list model.
#pragma once

#include "ipc/messages.h"

#include <QAbstractListModel>

namespace hdsp {

// Always has all slots, without names until the service has told them.
class SnapshotModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        NameRole = Qt::UserRole, // "name"
        FilledRole,              // "filled": has a mix for the present sample rate
        ActiveRole,              // "active": last stored or recalled; at most one
        ModifiedRole,            // "modified": the active one, if the mix has changed since
    };
    Q_ENUM(Role)

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // For MixerClient
    void set(const SnapshotsEvent &);

private:
    QVariant value(int slot, int role) const;

    SnapshotsEvent snapshots_;
};

} // namespace hdsp
