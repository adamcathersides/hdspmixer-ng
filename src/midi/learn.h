// SPDX-License-Identifier: GPL-2.0-or-later
// Finds the knob or button that somebody moves in order to have it learned.
#pragma once

#include "core/control_value.h"
#include "midi/mapping.h"
#include "midi/ports.h"

#include <map>
#include <optional>
#include <set>

namespace hdsp {

// What was found, and the options that fit what it sent.
struct Learned {
    MidiSource source;
    MappingOptions options = {};
};

// How many steps up or down an endless knob was turned; 0 for a value that the mode does
// not have, so that a wrong mode does nothing or little.
int encoderSteps(Encoder, int value);

// Internal to MidiControl: nobody else depends on this.
// For a level or pan, a knob: it has sent two values, because one alone can be a device
// that tells where its knobs are. An endless knob repeats values, and its mode is certain
// only if it was turned both ways: with one, the most common mode is taken. A
// control change with a lower half is seen by the two halves arriving together. Notes are
// none, as faders that feel the hand send them.
// For anything else, a button; for talkback once it is let go.
class SourceFinder {
public:
    explicit SourceFinder(ControlShape shape) : shape_(shape) { }
    // Once this message has decided it.
    std::optional<Learned> hear(const MidiInput &);

private:
    struct Heard {
        std::set<int> values;
        std::set<int> pressed; // those from 64 up
        bool down = false;     // a note
        int last = -1, count = 0, repeats = 0;
        bool paired = false; // with the lower half, 32 numbers higher
        int first = -1;      // the first value of both halves
    };
    std::optional<Learned> hearKnob(const MidiInput &);
    std::optional<Learned> hearHalf(const MidiInput &);
    std::optional<Learned> hearButton(const MidiInput &);

    ControlShape shape_;
    std::map<MidiSource, Heard> heard_;
    std::optional<MidiInput> before_; // the last control change
};

} // namespace hdsp
