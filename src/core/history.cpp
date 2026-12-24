// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/history.h"

#include <algorithm>
#include <utility>

namespace hdsp {

size_t History::find(const std::vector<Change> &changes, int origin, int64_t edit,
                     int64_t nowMs) const
{
    const ParamId &first = changes.front().id;
    const bool relinks = std::any_of(changes.begin(), changes.end(),
                                     [](const Change &c) { return c.id.kind == Kind::Link; });
    const size_t end = undo_.size() - std::min({ undo_.size(), fresh_, relinks ? 1 : kJoinable });
    for (size_t i = undo_.size(); i > end; --i) {
        const Step &step = undo_[i - 1];
        if (!step.closed && step.origin == origin && step.edit == edit
            && (edit != 0 || (step.first == first && nowMs - step.grownMs < 1000)))
            return i - 1;
        // Joining an older step than one that holds a control would spoil undo.
        // Levels mean something else across a change of links.
        if (step.relinks || std::any_of(changes.begin(), changes.end(),
                        [&](const Change &c) { return step.controls.contains(c.id); }))
            break;
    }
    return undo_.size();
}

void History::add(const std::vector<Change> &changes, int origin, int64_t edit, int64_t nowMs)
{
    if (std::none_of(changes.begin(), changes.end(),
                     [](const Change &c) { return isMixControl(c.id.kind); }))
        return;
    redo_.clear();
    const size_t at = find(changes, origin, edit, nowMs);
    if (at == undo_.size()) {
        undo_.push_back({ {}, changes.front().id, origin, edit, nowMs });
        ++fresh_;
    }

    Step &step = undo_[at];
    step.grownMs = nowMs;
    for (const Change &c : changes) {
        if (!isMixControl(c.id.kind))
            continue;
        const auto it = step.controls.try_emplace(c.id, Values{ c.before, c.value }).first;
        it->second.after = c.value;
        step.relinks |= c.id.kind == Kind::Link;
        if (it->second.after == it->second.before)
            step.controls.erase(it);
    }
    if (step.controls.empty()) {
        // The gesture is not to find its way into an older step of its own.
        for (size_t i = 0; i < at; ++i) {
            Step &older = undo_[i];
            if (older.origin == origin && older.edit == edit && (edit != 0 || older.first == step.first))
                older.closed = true;
        }
        undo_.erase(undo_.begin() + std::ptrdiff_t(at));
        --fresh_;
    } else if (undo_.size() > kMaxSteps) {
        undo_.pop_front();
    }
}

std::vector<Change> History::undo()
{
    fresh_ = 0;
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
    fresh_ = 0;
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
