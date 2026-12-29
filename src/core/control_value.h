// SPDX-License-Identifier: GPL-2.0-or-later
// Controls as something outside the window moves them: by positions from 0 to 1.
#pragma once

#include "core/param.h"
#include "core/target.h"

namespace hdsp {

enum class ControlShape {
    Level,
    Pan,
    Switch,
    Hold,  // talkback: on while it is held, see Engine::holdTalk
    Press, // an action: done once for each press
};
ControlShape shapeOf(Kind);
ControlShape shapeOf(const Target &);
// Whether it takes a range of values. The others are for buttons.
constexpr bool isKnob(ControlShape shape) { return shape == ControlShape::Level || shape == ControlShape::Pan; }

// Where the fader on screen is, 0..1. For pans and switches that is the value.
double positionOf(const ParamId &, double value);
// Clamps; NaN gives 0. A switch is on from 0.5 up. At the position of 0 dB a level
// is exactly 1.
double valueAt(const ParamId &, double position);

// The position that a controller's value 0..steps means; steps is 127 or 16383. For
// a pan the middle, 64 or 8192, is exactly 0.5. On a send, a 7-bit value within
// half a step of 0 dB is 0 dB.
double midiPosition(const ParamId &, int value, int steps);

} // namespace hdsp
