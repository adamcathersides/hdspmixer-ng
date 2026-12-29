// SPDX-License-Identifier: GPL-2.0-or-later
// Channel tables for every supported card and speed.
#pragma once

#include "core/param.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hdsp {

enum class CardType { Multiface, Digiface, Rpm, H9652, H9632, Madi, Aes, RayDat, Aio };
enum class Speed { Single, Double, Quad };

// What drives an HDSPe card: the kernel's own snd-hdspm, or snd-hdspe, which is
// installed separately and numbers some channels in another way. Stock for all others.
enum class CardDriver { Stock, SndHdspe };

struct Channel {
    int hw;           // source index (inputs, playbacks) or destination (outputs)
    int meter;        // index into the card's peak/RMS arrays
    std::string id;   // stable across speeds, e.g. "adat1.3"
    std::string name; // default label
};

struct OutputPair {
    int hwLeft;
    int hwRight;
};

struct Layout {
    std::vector<Channel> inputs, playbacks, outputs;
    std::vector<OutputPair> pairs; // pairs[i] is outputs[2i] and outputs[2i+1]
    int playbackOffset;            // added to a playback's hw to address the mixer

    const std::vector<Channel> &channels(Row) const;
};

// Analog expansion boards of the 9632. Ignored for other cards.
struct Expansion {
    bool in = false, out = false;
    bool operator==(const Expansion &) const = default;
};

// nullopt if the card lacks that speed. The driver changes hw and meter only, never the
// strips and their names.
std::optional<Layout> layoutFor(CardType, Speed, Expansion = {}, CardDriver = CardDriver::Stock);

// The largest numbering of any card's mixer, the HDSPe's.
inline constexpr int kMaxSources = 128, kMaxDestinations = 64;

// Whether the card's mixer has this crosspoint, in a layout or not. The driver
// does not check: it would use another crosspoint instead.
bool hasCrosspoint(CardType, int src, int dst);

// nullopt for other cards, and for an HDSP whose firmware is not loaded.
std::optional<CardType> cardTypeFromLongName(std::string_view);

} // namespace hdsp
