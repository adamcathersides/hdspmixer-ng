// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/midi_model.h"

namespace hdsp {

int MidiModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(state_.mappings.size());
}

QVariant MidiModel::data(const QModelIndex &, int) const
{
    return {};
}

void MidiModel::set(const MidiEvent &event)
{
    beginResetModel();
    state_ = event;
    endResetModel();
    emit stateChanged();
}

void MidiModel::set(const MidiLearnEvent &) { }

void MidiModel::set(const MidiWaitEvent &) { }

} // namespace hdsp
