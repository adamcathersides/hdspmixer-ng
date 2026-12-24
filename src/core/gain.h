// SPDX-License-Identifier: GPL-2.0-or-later
// Gain law: fader positions, linear levels, dB and hardware values.
// Levels are linear, 1.0 = 0 dB.
#pragma once

namespace hdsp {

inline constexpr double kMaxLevel = 2.0;
inline constexpr int kHwUnity = 32768; // the card's value for 0 dB
// Gains that differ by less are the same: above the rounding of level times pan,
// far below one step of the card.
inline constexpr double kSameGain = 1e-9;

// Send faders: position 0..1 maps to level 0..kMaxLevel.
double posToLevel(double pos);
double levelToPos(double level);

// Output faders: same curve, but the top of travel is 1.0 (0 dB).
double posToOutput(double pos);
double outputToPos(double level);

double levelToDb(double level); // -infinity for 0
double dbToLevel(double db);

// Hardware value 0..65535 (kHwUnity = 0 dB) for one source-to-destination gain.
// Negative or non-finite input gives 0.
int crosspoint(double level, double output, double side);

} // namespace hdsp
