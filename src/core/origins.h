// SPDX-License-Identifier: GPL-2.0-or-later
// Who changes the mixer, for Engine and its signals. The window's connections
// count up from 1; other sources are negative.
#pragma once

namespace hdsp {

inline constexpr int kEngineOrigin = 0; // the engine itself, undo and recall
inline constexpr int kMidiOrigin = -1;  // all of MIDI; -2 to -999 are kept for more of it
inline constexpr int kFirstOscOrigin = -1000;

// Of an OSC peer, counted from 0.
constexpr int oscOrigin(int peer)
{
    return kFirstOscOrigin - peer;
}

} // namespace hdsp
