// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/meter_store.h"

#include "ipc/messages.h"

#include <algorithm>
#include <utility>

namespace hdsp {

MeterStore::MeterStore(QObject *parent) : QObject(parent)
{
    clock_.start();
    overTimer_.setSingleShot(true);
    connect(&overTimer_, &QTimer::timeout, this, &MeterStore::expireOvers);
}

float MeterStore::peak(int index) const
{
    return contains(index) ? peak_[size_t(index)] : 0.0f;
}

float MeterStore::rms(int index) const
{
    return contains(index) ? rms_[size_t(index)] : 0.0f;
}

float MeterStore::heldPeak(int index) const
{
    return holdPeaks_ && contains(index) ? highest_[size_t(index)] : peak(index);
}

float MeterStore::loudest(int index) const
{
    return contains(index) ? loudest_[size_t(index)] : 0.0f;
}

bool MeterStore::over(int index) const
{
    return contains(index) && over_[size_t(index)] != 0;
}

void MeterStore::clearOvers()
{
    if (!anyOver_)
        return;
    std::fill(over_.begin(), over_.end(), 0);
    notify();
}

void MeterStore::clearHeld()
{
    std::fill(over_.begin(), over_.end(), 0);
    highest_ = loudest_ = peak_;
    emit heldCleared();
    notify();
}

void MeterStore::setOverSamples(int samples)
{
    if (std::exchange(overSamples_, samples) == samples)
        return;
    for (uint8_t &over : over_)
        if (over < samples)
            over = 0;
    emit optionsChanged();
    notify();
}

void MeterStore::setOverHoldMs(int ms)
{
    if (std::exchange(overHoldMs_, ms) == ms)
        return;
    emit optionsChanged();
    expireOvers();
}

void MeterStore::setHoldPeaks(bool hold)
{
    if (std::exchange(holdPeaks_, hold) == hold)
        return;
    highest_ = peak_;
    emit optionsChanged();
    notify();
}

// Puts out the lights whose time is over, and waits for the next.
void MeterStore::expireOvers()
{
    overTimer_.stop();
    if (overHoldMs_ <= 0)
        return;
    const qint64 now = clock_.elapsed();
    qint64 next = -1;
    bool some = false;
    for (size_t i = 0; i < over_.size(); ++i) {
        if (!over_[i])
            continue;
        const qint64 left = overAt_[i] + overHoldMs_ - now;
        if (left <= 0) {
            over_[i] = 0;
            some = true;
        } else if (next < 0 || left < next) {
            next = left;
        }
    }
    if (next >= 0)
        overTimer_.start(int(next));
    if (some)
        notify();
}

void MeterStore::setCount(int count)
{
    if (size_t(count) == peak_.size())
        return;
    peak_.assign(size_t(count), 0.0f);
    rms_.assign(size_t(count), 0.0f);
    highest_.assign(size_t(count), 0.0f);
    loudest_.assign(size_t(count), 0.0f);
    over_.assign(size_t(count), 0);
    overAt_.assign(size_t(count), 0);
    notify();
}

void MeterStore::setRmsCount(int count)
{
    if (std::exchange(rmsCount_, count) != count)
        notify();
}

void MeterStore::restart(const std::vector<int> &indices)
{
    if (indices.empty())
        return;
    for (int i : indices)
        if (contains(i))
            peak_[size_t(i)] = rms_[size_t(i)] = highest_[size_t(i)] = loudest_[size_t(i)] = 0.0f;
    emit heldCleared();
    notify();
}

void MeterStore::acceptFrame(QByteArrayView payload, std::span<const float> gains)
{
    if (payload.size() != qsizetype(peak_.size() * 9)
        || !decodeMeters(payload, peak_, rms_, frameOver_))
        return;
    for (size_t i = 0; i < std::min(gains.size(), peak_.size()); ++i) {
        peak_[i] *= gains[i];
        rms_[i] *= gains[i];
    }
    const qint64 now = clock_.elapsed();
    bool some = false;
    for (size_t i = 0; i < over_.size(); ++i) {
        highest_[i] = std::max(highest_[i], peak_[i]);
        loudest_[i] = std::max(loudest_[i], peak_[i]);
        if (frameOver_[i] == 0 || frameOver_[i] < overSamples_)
            continue;
        over_[i] = std::max(over_[i], frameOver_[i]);
        overAt_[i] = now;
        some = true;
    }
    if (some && overHoldMs_ > 0 && !overTimer_.isActive())
        overTimer_.start(overHoldMs_);
    notify();
}

void MeterStore::clear()
{
    std::fill(peak_.begin(), peak_.end(), 0.0f);
    std::fill(rms_.begin(), rms_.end(), 0.0f);
    std::fill(highest_.begin(), highest_.end(), 0.0f);
    std::fill(loudest_.begin(), loudest_.end(), 0.0f);
    std::fill(over_.begin(), over_.end(), 0);
    notify();
}

void MeterStore::notify()
{
    emit updated();
    const bool any = std::any_of(over_.begin(), over_.end(), [](uint8_t over) { return over != 0; });
    if (std::exchange(anyOver_, any) != any)
        emit anyOverChanged();
}

} // namespace hdsp
