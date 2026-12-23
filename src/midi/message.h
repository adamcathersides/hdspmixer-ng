// SPDX-License-Identifier: GPL-2.0-or-later
// The MIDI messages that the mixer uses.
#pragma once

#include <cstdint>

namespace hdsp {

struct MidiMessage {
    enum Type : uint8_t { ControlChange, NoteOn, NoteOff, PitchBend } type;
    uint8_t channel;    // 0..15
    uint8_t number = 0; // 0..127; 0 for pitch bend
    uint16_t value = 0; // 0..127; pitch bend 0..16383
    bool operator==(const MidiMessage &) const = default;
};

} // namespace hdsp
