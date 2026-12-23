// SPDX-License-Identifier: GPL-2.0-or-later
// Finds the knob or button that somebody moves in order to have it learned.
#pragma once

#include "core/control_value.h"
#include "midi/mapping.h"
#include "midi/ports.h"

#include <optional>

namespace hdsp {

// What was found, and the options that fit what it sent.
struct Learned {
    MidiSource source;
    MappingOptions options = {};
};

// Internal to MidiControl: nobody else depends on this.
class SourceFinder {
public:
    explicit SourceFinder(ControlShape shape) : shape_(shape) { }
    // Once this message has decided it.
    std::optional<Learned> hear(const MidiInput &);

private:
    ControlShape shape_;
};

} // namespace hdsp
