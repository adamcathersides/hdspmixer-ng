// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/history.h"

#include <algorithm>
#include <utility>

namespace hdsp {

bool History::joins(const ParamId &first, int origin, int64_t edit, int64_t nowMs) const
{
    if (sealed_ || undo_.empty())
        return false;
    const Step &step = undo_.back();
    if (step.origin != origin || step.edit != edit)
        return false;
    return edit != 0 || (step.first == first && nowMs - step.grownMs < 1000);
}

void History::add(const std::vector<Change> &changes, int origin, int64_t edit, int64_t nowMs)
{
    if (std::none_of(changes.begin(), changes.end(),
                     [](const Change &c) { return isMixControl(c.id.kind); }))
        return;
    redo_.clear();
    if (!joins(changes.front().id, origin, edit, nowMs))
        undo_.push_back({ {}, changes.front().id, origin, edit, nowMs });

    Step &step = undo_.back();
    step.grownMs = nowMs;
    for (const Change &c : changes) {
        if (!isMixControl(c.id.kind))
            continue;
        const auto it = step.controls.try_emplace(c.id, Values{ c.before, c.value }).first;
        it->second.after = c.value;
        if (it->second.after == it->second.before)
            step.controls.erase(it);
    }
    // A step that goes away leaves an older one, which this gesture is not to join.
    sealed_ = step.controls.empty();
    if (sealed_)
        undo_.pop_back();
    else if (undo_.size() > kMaxSteps)
        undo_.pop_front();
}

std::optional<double> History::before(const ParamId &first, const ParamId &control, int origin,
                                      int64_t edit, int64_t nowMs) const
{
    if (!joins(first, origin, edit, nowMs))
        return std::nullopt;
    const auto &controls = undo_.back().controls;
    const auto it = controls.find(control);
    return it == controls.end() ? std::nullopt : std::optional(it->second.before);
}

std::vector<Change> History::undo()
{
    sealed_ = true;
    std::vector<Change> changes;
    if (undo_.empty())
        return changes;
    for (const auto &[id, values] : undo_.back().controls)
        changes.push_back({ id, values.before });
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
    return changes;
}

std::vector<Change> History::redo()
{
    sealed_ = true;
    std::vector<Change> changes;
    if (redo_.empty())
        return changes;
    for (const auto &[id, values] : redo_.back().controls)
        changes.push_back({ id, values.after });
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
    return changes;
}

void History::clear()
{
    undo_.clear();
    redo_.clear();
}

} // namespace hdsp
