// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/takeover.h"

#include <algorithm>
#include <cmath>

namespace hdsp {
namespace {

// A longer step may be a jump to another place, as after a bank switch, unless the
// knob was on its way.
constexpr double kMaxStep = 0.1;
constexpr int64_t kTurningMs = 150;
// However quickly the knob turns: a longer step up is taken for a wrong value.
constexpr double kMaxQuickRise = 0.3;
constexpr double kNear = 0.012;
// Some knobs never send their first or last value, and so could not reach a control
// that is at its end.
constexpr double kEnd = 0.05;
constexpr double kRounding = 1e-9;

} // namespace

Takeover::Result Takeover::move(double position, double step, double value, double present,
                                int64_t nowMs, bool byHand)
{
    if (!std::isfinite(position) || !std::isfinite(present))
        return Result::Wait;
    const std::optional<double> last = last_;
    const bool inOneStep = last && std::abs(position - *last) <= kMaxStep + kRounding;
    const bool quickly = turning_ && nowMs - movedMs_ <= kTurningMs
        && position - present <= kMaxQuickRise + kRounding;
    if (last != position) {
        last_ = position;
        movedMs_ = nowMs;
    }

    if (std::abs(position - present) <= step / 2 + kRounding) {
        // If something else has brought the control here, the hand has not moved it yet. The
        // device may only be returning what it was sent.
        if (given_ != value)
            turning_ = false;
        given_ = value;
        return Result::Same;
    }
    if (given_ == value) {
        // One of several targets can be away from the knob, moved by its group.
        const bool there = std::abs(position - present) <= kMaxStep + kNear;
        if (quickly || (inOneStep && there)) {
            turning_ |= byHand;
            return Result::Follow;
        }
    }
    release();
    const bool passed = inOneStep && std::min(*last, position) <= present
        && present <= std::max(*last, position);
    const bool atEnd = inOneStep && position != *last
        && (std::max(position, present) <= kEnd || std::min(position, present) >= 1.0 - kEnd);
    if (passed || atEnd || std::abs(position - present) <= kNear + kRounding) {
        turning_ = byHand;
        return Result::TakeOver;
    }
    return Result::Wait;
}

void Takeover::follow(double value)
{
    given_ = value;
}

void Takeover::release()
{
    given_.reset();
    turning_ = false;
}

void Takeover::forget()
{
    release();
    last_.reset();
}

} // namespace hdsp
