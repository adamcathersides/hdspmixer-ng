// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/meter_store.h"

#include "ipc/messages.h"

#include <algorithm>

namespace hdsp {

float MeterStore::peak(int index) const
{
    return contains(index) ? peak_[size_t(index)] : 0.0f;
}

float MeterStore::rms(int index) const
{
    return contains(index) ? rms_[size_t(index)] : 0.0f;
}

bool MeterStore::over(int index) const
{
    return contains(index) && over_[size_t(index)] != 0;
}

void MeterStore::clearOvers()
{
    if (std::none_of(over_.begin(), over_.end(), [](uint8_t over) { return over != 0; }))
        return;
    std::fill(over_.begin(), over_.end(), 0);
    emit updated();
}

void MeterStore::setCount(int count)
{
    if (size_t(count) == peak_.size())
        return;
    peak_.assign(size_t(count), 0.0f);
    rms_.assign(size_t(count), 0.0f);
    over_.assign(size_t(count), 0);
    emit updated();
}

void MeterStore::acceptFrame(QByteArrayView payload)
{
    if (payload.size() != qsizetype(peak_.size() * 9)
        || !decodeMeters(payload, peak_, rms_, frameOver_))
        return;
    for (size_t i = 0; i < over_.size(); ++i)
        over_[i] |= frameOver_[i];
    emit updated();
}

void MeterStore::clear()
{
    std::fill(peak_.begin(), peak_.end(), 0.0f);
    std::fill(rms_.begin(), rms_.end(), 0.0f);
    std::fill(over_.begin(), over_.end(), 0);
    emit updated();
}

} // namespace hdsp
