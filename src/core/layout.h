// SPDX-License-Identifier: GPL-2.0-or-later
// Channel tables for every supported card and speed.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hdsp {

enum class CardType { Multiface, Digiface, Rpm, H9652, H9632, Madi, Aes, RayDat, Aio };
enum class Speed { Single, Double, Quad };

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
};

// Analog expansion boards of the 9632. Ignored for other cards.
struct Expansion {
    bool in = false, out = false;
    bool operator==(const Expansion &) const = default;
};

// nullopt if the card lacks that speed.
std::optional<Layout> layoutFor(CardType, Speed, Expansion = {});

// nullopt for other cards, and for an HDSP whose firmware is not loaded.
std::optional<CardType> cardTypeFromLongName(std::string_view);

} // namespace hdsp
