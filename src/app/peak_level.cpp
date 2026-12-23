// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/peak_level.h"

#include <cmath>
#include <utility>

namespace hdsp {

void PeakLevel::setIndex(int index)
{
    if (std::exchange(index_, index) == index)
        return;
    read();
    emit indexChanged();
}

void PeakLevel::setSource(MeterStore *source)
{
    if (source == source_)
        return;
    if (source_)
        source_->disconnect(this);
    source_ = source;
    if (source_)
        connect(source_, &MeterStore::updated, this, &PeakLevel::read);
    read();
    emit sourceChanged();
}

QString PeakLevel::text() const
{
    // Never "-0.0"
    return tenths_ == kNone ? QString() : QString::number(tenths_ == 0 ? 0.0 : tenths_ / 10.0, 'f', 1);
}

void PeakLevel::read()
{
    const float level = source_ ? source_->loudest(index_) : 0.0f;
    const bool over = source_ && source_->over(index_);
    if (level == level_ && over == over_)
        return;
    level_ = level;
    const int tenths = level > 0.0f ? int(std::lround(200.0 * std::log10(double(level)))) : kNone;
    const bool same = tenths == tenths_ && over == over_;
    tenths_ = tenths;
    over_ = over;
    if (!same)
        emit changed();
}

} // namespace hdsp
