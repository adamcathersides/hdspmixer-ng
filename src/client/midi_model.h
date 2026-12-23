// SPDX-License-Identifier: GPL-2.0-or-later
// The MIDI mappings as a list model, and what is being learned.
#pragma once

#include "ipc/messages.h"

#include <QAbstractListModel>
#include <QString>

namespace hdsp {

class MidiModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged) // empty: MIDI works
public:
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;

    QString problem() const { return state_.problem; }

    // For MixerClient
    void set(const MidiEvent &);
    void set(const MidiLearnEvent &);
    void set(const MidiWaitEvent &);

signals:
    void stateChanged();

private:
    MidiEvent state_;
};

} // namespace hdsp
