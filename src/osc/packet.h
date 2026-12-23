// SPDX-License-Identifier: GPL-2.0-or-later
// OSC 1.0 packets. What comes in may be hostile.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace hdsp::osc {

inline constexpr size_t kMaxPacket = 8192, kMaxSent = 1400, kMaxMessages = 512, kMaxAddress = 128;
inline constexpr int kMaxDepth = 4; // of bundles in each other

struct Nil {
    bool operator==(const Nil &) const = default;
};
// By type tag: i h f d T/F s/S N. Known types without a use here are Nil, too.
using Argument = std::variant<int32_t, int64_t, float, double, bool, std::string, Nil>;

struct Message {
    std::string address;
    std::vector<Argument> arguments;
    bool operator==(const Message &) const = default;
};

// Bundles are flattened, in order. nullopt if anything in the packet is wrong: then
// none of it counts. Time tags are ignored: everything is for now.
std::optional<std::vector<Message>> decode(std::span<const std::byte>);

// As few packets of at most kMaxSent bytes as it takes: one message alone, more as a
// bundle. A message that does not fit in one is left out.
std::vector<std::vector<std::byte>> encode(std::span<const Message>);

// nullopt for text, Nil and NaN
std::optional<double> number(const Argument &);

} // namespace hdsp::osc
