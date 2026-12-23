// SPDX-License-Identifier: GPL-2.0-or-later
// Soft takeover: whether a control may follow a knob that cannot know where the
// control is. All positions are 0..1, as on screen.
#pragma once

#include <cstdint>
#include <optional>

namespace hdsp {

// One hand on one control. The caller does what the result says, and tells follow
// what the mixer has then. At first the control waits.
class Takeover {
public:
    enum class Result {
        Follow,
        TakeOver, // the same, after waiting
        Same,     // the control is there already: change nothing. It follows from here.
        Wait,     // change nothing
    };
    // The hand's knob is at position now, and its steps are of this size. The mixer
    // has value for the control, which is at present.
    // What a device may only be returning is not known to be byHand: it does not start a
    // turn, but one that goes on may pass it.
    Result move(double position, double step, double value, double present, int64_t nowMs,
                bool byHand = true);
    void follow(double value); // the mixer has this now, because of the hand
    void release();            // wait again
    void forget();             // the same, and where the knob is is no longer known

private:
    std::optional<double> given_; // the mixer's value while following
    std::optional<double> last_;  // where the knob was
    int64_t movedMs_ = 0;         // when it got there
    bool turning_ = false;        // the hand has moved the control since that waited
};

} // namespace hdsp
