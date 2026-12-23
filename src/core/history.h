// SPDX-License-Identifier: GPL-2.0-or-later
// Undo and redo of the mix.
#pragma once

#include "core/mixer.h"

#include <cstdint>
#include <deque>
#include <map>
#include <vector>

namespace hdsp {

class History {
public:
    static constexpr size_t kMaxSteps = 200;

    // One user action. It joins the newest step, of the newest 16 since the last undo
    // or redo, that came from the same origin and has the same edit number; or if both
    // edit numbers are 0, began with the same first control and last grew less than
    // 1000 ms ago. Only if no newer step holds any of its controls, so that undo stays
    // exact. A step with a Link change is not joined past, and an action with one
    // joins the newest step only. Clears redo. Only mix controls are recorded.
    void add(const std::vector<Change> &, int origin, int64_t edit, int64_t nowMs);

    std::vector<Change> undo(); // values to store, in no special order; empty if none
    std::vector<Change> redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void clear();

private:
    struct Values {
        double before, after;
    };
    struct Step {
        std::map<ParamId, Values> controls;
        ParamId first;
        int origin;
        int64_t edit;
        int64_t grownMs;
        bool closed = false; // its gesture is not to join it
        bool relinks = false; // has changed a Link
    };

    static constexpr size_t kJoinable = 16;

    // The index in undo_ of the step to join, or its size for none.
    size_t find(const std::vector<Change> &, int origin, int64_t edit, int64_t nowMs) const;

    std::deque<Step> undo_, redo_; // the newest at the back
    size_t fresh_ = 0;             // how many at the back came after the last undo or redo
};

} // namespace hdsp
