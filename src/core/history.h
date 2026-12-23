// SPDX-License-Identifier: GPL-2.0-or-later
// Undo and redo of the mix.
#pragma once

#include "core/mixer.h"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <vector>

namespace hdsp {

class History {
public:
    static constexpr size_t kMaxSteps = 200;

    // One user action. It joins the newest step if that came from the same origin and
    // has the same edit number; or if both edit numbers are 0, the first control is the
    // same and less than 1000 ms have passed since that step last grew. Clears redo.
    // Only mix controls are recorded. The first action after undo or redo starts a new step.
    void add(const std::vector<Change> &, int origin, int64_t edit, int64_t nowMs);

    // The value a control had before the step that such an action would join; nullopt if none.
    std::optional<double> before(const ParamId &first, const ParamId &control, int origin,
                                 int64_t edit, int64_t nowMs) const;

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
    };

    bool joins(const ParamId &first, int origin, int64_t edit, int64_t nowMs) const;

    std::deque<Step> undo_, redo_; // the newest at the back
    bool sealed_ = false;          // the newest step is not to be joined
};

} // namespace hdsp
